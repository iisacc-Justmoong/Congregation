#include <Workspace/WorkspaceView.h>
#include <Workspace/NavigatorInspectorState.h>
#include <Shared/Style.h>
#include <LVUI>
#include <iiGUI>
#include <iiSDKCore>
namespace ii::gui { struct TextInputRevision; }
#include <iiGUI/WidgetState.h>
#include <iiSharedCanvas>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
template<class T>T take(ii::core::Result<T> value){
    if(!value){if(value.error().cause)std::rethrow_exception(value.error().cause);throw std::runtime_error(value.error().message);}
    return std::move(*value);
}
void good(ii::core::Result<void> value){
    if(!value){if(value.error().cause)std::rethrow_exception(value.error().cause);throw std::runtime_error(value.error().message);}
}
ii::gui::Widget widget(const std::shared_ptr<ii::gui::detail::WidgetState>& tree,std::string_view suffix){
    const auto nodes=take(tree->snapshots());
    const auto found=std::ranges::find_if(nodes,[&](const auto& node){
        if (suffix.starts_with("/option-") && suffix != "/option-segments") {
            const int index = std::stoi(std::string(suffix.substr(8)));
            return index >= 0 && std::size_t(index) < congregation::native::inspector_segments.size() &&
                   node.id.ends_with("/inspector-segment") &&
                   node.accessibility_name == congregation::native::inspector_segments[std::size_t(index)].name;
        }
        return node.id.ends_with(suffix);
    });
    if(found==nodes.end())throw std::runtime_error("Workspace control did not mount: "+std::string(suffix));
    return take(tree->find(found->id));
}

// A newly created document contributes one authored cell to a wider ruler.
void check_new_canvas_timeline(const std::shared_ptr<ii::gui::detail::WidgetState>& tree,
                               congregation::native::WorkspaceView& view,
                               congregation::native::TimelineModel& model) {
    using namespace ii::gui;
    using congregation::native::Metric;
    const auto previous = model.state.get();
    iiSharedCanvas::Document document;
    document.extent = {8, 8};
    document.assets.emplace_back(iiSharedCanvas::RasterAsset{"blank", makeRasterLayer(8, 8, 0)});
    document.layers.emplace_back(iiSharedCanvas::StaticBitmapLayer{
        {"paint", "Paint layer"}, iiSharedCanvas::StaticBitmapContent{"blank"}});
    model.set_duration(1.0 / previous.rate);
    model.scrub(0);
    view.refresh_document(document, "paint");

    const auto frame_pitch = [&](int first = 0, int count = 1) {
        const auto drawing = take(tree->drawing_snapshot({1999, 1080}));
        const auto ruler = take(widget(tree, "/timeline-ruler").snapshot()).bounds;
        const auto row = take(widget(tree, "/retained-row-0").snapshot()).bounds;
        const auto state = model.state.get();
        const auto start = ruler.x + Metric::timelineColumnsWidth;
        const auto near = [](double a, double b) { return std::abs(a - b) < .05; };
        std::vector<float> marks;
        std::vector<Rect> cells;
        const auto inspect = [&](const auto& panels) {
            for (const auto& panel : panels) {
                const auto& bounds = panel.bounds;
                if (bounds.x < start - .05 || bounds.x >= ruler.x + ruler.width) continue;
                if (near(bounds.width, Metric::stroke1) &&
                    (near(bounds.y, ruler.y + Metric::size18) || near(bounds.y, ruler.y + Metric::size26)))
                    marks.push_back(bounds.x);
                if (near(bounds.y, row.y) && near(bounds.height, Metric::size20)) cells.push_back(bounds);
            }
        };
        inspect(drawing.panels);
        for (const auto& overlay : drawing.overlays) inspect(overlay.panels);
        std::ranges::sort(marks);
        require(marks.size() > 2 && near(marks.front(), start),
                "A one-frame document must show future frame ticks on its ruler");
        const auto pitch = marks[1] - marks[0];
        require(pitch > 0 && near(marks[2] - marks[1], pitch),
                "Future ruler marks did not follow the frame grid");
        require(cells.size() == 1 && near(cells.front().x, start + first * pitch) &&
                near(cells.front().width, count * pitch),
                "A timeline row must occupy the cells defined by its layer timing");
        bool future_label = false;
        const auto inspect_labels = [&](const auto& texts) {
            for (const auto& text : texts) {
                if (!near(text.bounds.y, ruler.y) || text.bounds.x < start - .05 ||
                    !text.text.ends_with("s")) continue;
                const auto seconds = std::stod(text.text);
                const auto frame = std::round((text.bounds.x - start) / pitch);
                require(std::abs(seconds - frame / state.rate) < .0006,
                        "A ruler time label was not aligned to a frame tick");
                future_label |= seconds > state.duration;
            }
        };
        inspect_labels(drawing.texts);
        for (const auto& overlay : drawing.overlays) inspect_labels(overlay.texts);
        if (state.duration < congregation::native::TimelinePosition{}.duration)
            require(future_label, "The ruler did not label time beyond the authored frames");
        return pitch;
    };
    const auto ordinary_pitch = frame_pitch();
    require(model.set_zoom(2.0) && frame_pitch() > ordinary_pitch &&
            std::abs(take(widget(tree, "/timeline-start").snapshot()).value - 1.0 / 7.0) < .001,
            "A model zoom change must update the timeline grid and its slider");
    const auto zoom = take(widget(tree, "/timeline-start").snapshot()).bounds;
    const auto point = [&](double x) {
        const auto y = zoom.y + zoom.height / 2;
        good(tree->input({.kind=WidgetInputKind::pointer_down, .x=x, .y=y, .buttons=1}));
        good(tree->input({.kind=WidgetInputKind::pointer_up, .x=x, .y=y}));
    };
    point(zoom.x + zoom.width * .7);
    require(frame_pitch() > ordinary_pitch && model.zoom.get() > 2.0 && document.timeline.frameCount == 1 &&
            model.state.get().duration == 1.0 / previous.rate,
            "Timeline zoom did not expand the frame grid without changing the document duration");
    point(zoom.x + 1);
    document.timeline.frameCount = 4;
    model.set_duration(4.0 / previous.rate);
    view.refresh_document(document, "paint");
    frame_pitch();
    iiSharedCanvas::layerProperties(document.layers.front()).frameRange = iiSharedCanvas::LayerFrameRange{2, 3};
    view.apply_document_change(document, "paint", {congregation::native::DocumentChangeKind::properties, "paint"});
    frame_pitch(2);

    document.assets.emplace_back(iiSharedCanvas::VideoAsset{
        "movie", {24, 1}, {makeRasterLayer(8, 8, 0xff000000)}});
    document.layers.front() = iiSharedCanvas::VideoLayer{
        {"video", "Video layer"}, iiSharedCanvas::StaticSource{"movie"},
        {0, {}, iiSharedCanvas::VideoEndBehavior::Hold}};
    view.refresh_document(document, "video");
    frame_pitch(0, 4);

    document.timeline = {{25, 2}, 70};
    document.layers.front() = iiSharedCanvas::DynamicBitmapLayer{
        {"animated", "Animated raster"}, iiSharedCanvas::KeyframedSource{{0}}};
    iiSharedCanvas::layerProperties(document.layers.front()).frameRange = iiSharedCanvas::LayerFrameRange{0, 62};
    document.frames = {{0, {{"animated", "blank"}}}};
    model.set_rate(12.5);
    model.set_duration(70.0 / 12.5);
    view.refresh_document(document, "animated");
    require(model.state.get().rate == 12.5, "The timeline must retain a fractional frame rate");
    frame_pitch(0, 63);

    // Drive the retained widget tree without opening a native application or
    // window. The button, ruler hit test and projected document boundaries
    // must agree with the model both before and after a structural change.
    const bool previous_snap = model.snap_enabled.get();
    model.snap_enabled.set(false);
    (void)model.set_zoom(1);
    model.set_rate(24);
    document.timeline = {{24, 1}, 200};
    document.layers.front() = iiSharedCanvas::DynamicBitmapLayer{
        {"animated", "Animated raster"}, iiSharedCanvas::KeyframedSource{{4}}};
    iiSharedCanvas::layerProperties(document.layers.front()).frameRange = iiSharedCanvas::LayerFrameRange{0, 199};
    document.frames = {{4, {{"animated", "blank"}}}};
    model.set_duration(200.0 / 24.0);
    model.scrub(0);
    view.refresh_document(document, "animated");
    const auto ruler = take(widget(tree, "/timeline-ruler").snapshot()).bounds;
    const auto pitch = (ruler.width - Metric::timelineColumnsWidth) / 200.0;
    require(pitch > 0 && pitch * .6 < Metric::space8 && pitch * 4.6 > Metric::space8,
            "The timeline snap fixture does not distinguish the nearest boundary");
    const auto click = [&](double x, double y) {
        good(tree->input({.kind=WidgetInputKind::pointer_down, .x=x, .y=y, .buttons=1}));
        good(tree->input({.kind=WidgetInputKind::pointer_up, .x=x, .y=y}));
    };
    const auto ruler_x = ruler.x + Metric::timelineColumnsWidth + pitch * 4.6;
    const auto ruler_y = ruler.y + ruler.height / 2;
    click(ruler_x, ruler_y);
    require(model.frame() == 5, "Disabled timeline snapping changed the ruler position");
    const auto magnet = take(widget(tree, "/timeline-snap").snapshot()).bounds;
    click(magnet.x + magnet.width / 2, magnet.y + magnet.height / 2);
    require(model.snap_enabled.get(), "The retained timeline magnet did not enable snapping");
    click(ruler_x, ruler_y);
    require(model.frame() == 4, "The ruler did not snap to the document keyframe");
    document.layers.front() = iiSharedCanvas::DynamicBitmapLayer{
        {"animated", "Animated raster"}, iiSharedCanvas::KeyframedSource{{8}}};
    iiSharedCanvas::layerProperties(document.layers.front()).frameRange = iiSharedCanvas::LayerFrameRange{0, 199};
    document.frames = {{8, {{"animated", "blank"}}}};
    view.apply_document_change(document, "animated", {congregation::native::DocumentChangeKind::structure});
    click(ruler_x, ruler_y);
    require(model.frame() == 5, "A document change left a stale timeline snap target");
    model.snap_enabled.set(previous_snap);
    model.set_rate(previous.rate);
    model.set_duration(previous.duration);
    model.scrub(double(previous.frame) / previous.rate);
}

void input_loop_trace(){
    using namespace ii::gui;
    struct Model final { ii::core::Observable<int> x{0}, y{0}; int events=0; };
    auto model=std::make_shared<Model>();
    auto graph=std::make_shared<lvui::native::Bindings>();
    std::vector<int> shown;
    take(graph->bind([&](lvui::native::ReadContext& context){return context.read(model->x)+context.read(model->y);},
                     [&](int value)->ii::core::Result<void>{shown.push_back(value);return {};}));
    auto input=lvui::native::scoped_function<ii::core::Result<bool>>(model,graph,
        [](const auto& scope,const WidgetInput& event)->ii::core::Result<bool>{
            if(event.kind==WidgetInputKind::pointer_down||event.kind==WidgetInputKind::pointer_move||event.kind==WidgetInputKind::pointer_up){
                const auto n=++scope->events;scope->x.set(n);scope->y.set(n);
            }
            return true;
        });
    auto tree=std::make_shared<detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"trace-host",{640,480}));
    std::optional<ii::gui::NativeEventListener> listener;
    good(host.set_content([&](auto& builder)->ii::core::Result<void>{
        auto created=ii::gui::NativeEventListener::create(builder,{},"trace-listener",{320,180},
            {.input=[input](const WidgetInput& event) mutable {return input(event);}});
        if(!created)return std::unexpected(created.error());listener=*created;return {};
    }));
    const auto bounds=take(listener->root().snapshot()).bounds;
    ii::runtime::EventLoop loop(128);
    constexpr int moves=64,total=moves+2;
    for(int index=0;index<total;++index){
        WidgetInput event{.kind=index==0?WidgetInputKind::pointer_down:index==total-1?WidgetInputKind::pointer_up:WidgetInputKind::pointer_move,
                          .x=bounds.x+5+index,.y=bounds.y+5,.device=PointerDevice::pen,
                          .pressure=.5,.timestamp=double(index),.buttons=index==total-1?0u:1u};
        require(bool(loop.post([tree,event]{good(tree->input(event));})),"Trace input admission failed");
    }
    while(loop.stats().pending)loop.poll({.max_callbacks=128,.max_time=std::chrono::seconds(5)});
    const auto stats=loop.stats();
    std::cout<<"INPUT_LOOP_TRACE submitted="<<stats.submitted<<" executed="<<stats.executed
             <<" input="<<model->events<<" effects="<<shown.size()-1<<" final="<<shown.back()<<'\n';
    require(stats.submitted==total&&stats.executed==total&&model->events==total&&
            shown.size()==std::size_t(total+1)&&shown.back()==2*total,
            "Repeated input did not produce one coherent binding update per loop task");
    good(host.clear_content());tree->close();
}
}
int main(int argc,char** argv){
    if(argc!=2)throw std::runtime_error("Expected the Figma resource directory");
    const auto brush_previews = congregation::native::load_brush_study_previews(argv[1]);
    require(std::ranges::all_of(brush_previews, [](const auto& image) { return bool(image); }),
            "A bundled Figma brush study preview could not be loaded");
    input_loop_trace();
    using namespace ii::gui;
    auto tree=std::make_shared<detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"host",{1999,1080}));
    auto model=std::make_shared<congregation::ui::EditorBackend>();model->licensed.set(true);
    congregation::ui::NavigatorInspectorBackend selection_navigator(model, {0, 0, 0, 1}, {1, 1, 1, 1}, {1, 0, 0, 1});
    require(selection_navigator.selection_context() == model->selected_content,
            "Navigator did not receive the editor selection context");
    auto rail_editor = std::make_shared<congregation::ui::EditorBackend>();
    congregation::ui::InspectorRailState rail_state(rail_editor);
    const auto& rail_rows = rail_state.rows.get();
    if (rail_rows.size() != 21 || !rail_rows[0]->selected.get())
        throw std::runtime_error("Inspector rail initial selection is invalid");
    const auto untouched_revision = rail_rows[3]->selected.revision();
    rail_rows[5]->activate();
    if (rail_editor->option_tab.get() != 5 || rail_rows[0]->selected.get() || !rail_rows[5]->selected.get() ||
        rail_rows[3]->selected.revision() != untouched_revision)
        throw std::runtime_error("Inspector rail changed unrelated selection state");
    auto view=std::make_shared<congregation::native::WorkspaceView>(model,argv[1]);
    congregation::ui::Action action=congregation::ui::Action::quit;
    model->perform=[&](auto value){action=value;};
    good(host.set_content([&](auto& builder)->ii::core::Result<void>{view->build(builder,{});return builder.retain(view);}));
    auto frame=take(tree->drawing_snapshot({1999,1080}));
    // Figma 518:24284 replaces the old horizontal strip with a vertical rail.
    const auto color_bounds=take(widget(tree,"/color-picker-panel").snapshot()).bounds;
    const auto inspector_bounds=take(widget(tree,"/inspector").snapshot()).bounds;
    require(std::abs(color_bounds.y-inspector_bounds.y)<.01,
            "Inspector has an obsolete strip above the color picker");
    const auto segment_bounds=take(widget(tree,"/option-segments").snapshot()).bounds;
    const auto rail_bounds=take(widget(tree,"/inspector-rail-scroll").snapshot()).bounds;
    require(std::abs(segment_bounds.width-22)<.01 &&
            std::abs(rail_bounds.x+rail_bounds.width-inspector_bounds.x)<.01 &&
            std::abs(rail_bounds.height-inspector_bounds.height)<.01,
            "Inspector rail must stretch vertically immediately before the panel");
    for(int i=0;i<static_cast<int>(congregation::native::inspector_segments.size());++i) {
        const auto bounds=take(widget(tree,"/option-"+std::to_string(i)).snapshot()).bounds;
        require(std::abs(bounds.width-22)<.01 && std::abs(bounds.height-22)<.01 &&
                std::abs(bounds.y-segment_bounds.y-i*24)<.01,
                "Inspector icon buttons lost their Figma size or spacing");
    }
    auto color_panel=widget(tree,"/color-picker-panel");
    require(take(color_panel.snapshot()).visible,"Brush lost its Figma color picker");
    model->selected_tool.set("move");
    require(!take(color_panel.snapshot()).visible,"Move incorrectly shows a color picker");
    model->selected_tool.set("pencil");
    require(take(color_panel.snapshot()).visible,"Pencil lost its Figma color picker");
    model->selected_tool.set("eraser");
    require(!take(color_panel.snapshot()).visible,"Eraser incorrectly shows a color picker");
    model->selected_tool.set("brush");
    bool has_icons=!frame.images.empty();
    for(const auto& layer:frame.overlays)has_icons|=!layer.images.empty();
    require(has_icons,"Workspace did not draw its native icons");
    require(take(widget(tree,"/timeline").snapshot()).bounds.height==296,
            "Timeline did not preserve the Figma content height");
    check_new_canvas_timeline(tree, *view, *model->timeline);
    const auto new_layer_button = widget(tree, "/add-layer");
    const auto new_layer_bounds = take(new_layer_button.snapshot()).bounds;
    if (std::abs(new_layer_bounds.width - 40) >= .01 || std::abs(new_layer_bounds.height - 22) >= .01)
        throw std::runtime_error("New layer dropdown size: " + std::to_string(new_layer_bounds.width) + " x " + std::to_string(new_layer_bounds.height));
    good(new_layer_button.activate());
    require(action == congregation::ui::Action::open_new_layer_menu,
            "New layer must open its menu instead of creating a layer immediately");
    iiSharedCanvas::Document document;
    document.extent={8,8};document.timeline.frameCount=48;
    document.assets.emplace_back(iiSharedCanvas::RasterAsset{"asset-test",makeRasterLayer(8,8,0xffff0000U)});
    document.assets.emplace_back(iiSharedCanvas::RasterAsset{"asset-next",makeRasterLayer(8,8,0xff00ff00U)});
    document.assets.emplace_back(iiSharedCanvas::RasterAsset{"asset-blue",makeRasterLayer(8,8,0xff0000ffU)});
    document.layers.emplace_back(iiSharedCanvas::StaticBitmapLayer{
        {"layer-blue", "Other layer"}, iiSharedCanvas::StaticBitmapContent{"asset-blue"}});
    iiSharedCanvas::DynamicBitmapLayer layer;
    layer.properties.id="layer-test"; layer.properties.name="Timeline test layer";
    layer.content.frameIndices={0,7};
    document.layers.emplace_back(std::move(layer));
    document.assets.emplace_back(iiSharedCanvas::RasterAsset{"mask-test",makeRasterLayer(8,8,0xffffffffU)});
    iiSharedCanvas::LayerMask layer_mask; layer_mask.assetId = "mask-test";
    iiSharedCanvas::layerProperties(document.layers.back()).appearance.rasterMask = layer_mask;
    document.frames.push_back(iiSharedCanvas::Frame{0,{{"layer-test","asset-test"}}});
    document.frames.push_back(iiSharedCanvas::Frame{7,{{"layer-test","asset-next"}}});
    document.audioTracks.push_back({"audio-test", "Audio test track"});
    model->timeline->scrub(0);
    view->refresh_document(document,"layer-test");
    good(widget(tree, "/layer-mask").activate());
    require(action == congregation::ui::Action::create_layer_mask, "Layer mask button did not dispatch its action");
    good(widget(tree, "/clipping-mask").activate());
    require(action == congregation::ui::Action::toggle_clipping_mask, "Clipping button did not dispatch its action");
    good(widget(tree, "/delete-layer").activate());
    require(action == congregation::ui::Action::delete_timeline_target, "Timeline delete did not dispatch the active target action");
    std::string selected_mask;
    model->mask_selected = [&](std::string key) { selected_mask = std::move(key); };
    good(widget(tree, "/row-mask-0").activate());
    require(selected_mask == "layer-test", "Accessible layer mask button did not select its layer");
    const auto layers_before_isolation = document.layers.size();
    const auto original_visibility = iiSharedCanvas::layerProperties(document.layers.front()).visible;
    model->isolated_layer_filter.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-0").snapshot()).visible &&
            !take(widget(tree, "/retained-row-1").snapshot()).visible &&
            document.layers.size() == layers_before_isolation &&
            iiSharedCanvas::layerProperties(document.layers.front()).visible == original_visibility,
            "Layer isolation changed the document or retained an unrelated row");
    view->select_layers("layer-test", {"layer-blue", "layer-test"});
    require(!view->begin_layer_rename(), "Multi-selection opened a single-layer rename editor");
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-0").snapshot()).visible &&
            take(widget(tree, "/retained-row-1").snapshot()).visible &&
            !take(widget(tree, "/retained-row-2").snapshot()).visible,
            "Isolation failed to show the complete visual layer selection");
    view->select_layer("layer-test");
    (void)take(tree->drawing_snapshot({1999,1080}));
    selected_mask.clear();
    good(widget(tree, "/row-mask-0").activate());
    require(selected_mask == "layer-test", "Isolated mask button addressed a different layer");
    const auto saved_selection_callback = model->selected;
    const auto saved_move_callback = model->moved;
    std::string isolated_selection;
    bool isolated_move = false;
    model->selected = [&](std::string key) { isolated_selection = std::move(key); };
    model->moved = [&](std::string, std::string, std::string) { isolated_move = true; };
    const auto isolated_row = take(widget(tree, "/retained-row-0").snapshot()).bounds;
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,
                      .x=isolated_row.x+60, .y=isolated_row.y+10, .buttons=1}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,
                      .x=isolated_row.x+60, .y=isolated_row.y+40}));
    require(isolated_selection == "layer-test" && !isolated_move,
            "Isolated input selected the wrong layer or reordered hidden rows");
    model->selected = saved_selection_callback;
    model->moved = saved_move_callback;
    view->select_layer("layer-blue");
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-0").snapshot()).visible &&
            !take(widget(tree, "/row-mask-0").snapshot()).visible,
            "The filtered row did not follow a changed layer selection");
    model->isolated_layer_filter.set(false);
    view->select_layer("layer-test");
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-1").snapshot()).visible &&
            take(widget(tree, "/row-mask-0").snapshot()).visible,
            "Disabling isolation did not restore the original rows");
#if CONGREGATION_LAYER_NAME_FILTER
    model->layer_name_search_active.set(true);
    const auto search_editor = widget(tree, "/layer-name-search-editor");
    require(take(search_editor.snapshot()).visible && take(search_editor.snapshot()).focused,
            "Find Layers did not expose and focus the name search");
    good(tree->input({.kind=ii::gui::WidgetInputKind::text, .text="other"}));
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-0").snapshot()).visible &&
            !take(widget(tree, "/row-mask-0").snapshot()).visible &&
            !take(widget(tree, "/retained-row-1").snapshot()).visible &&
            document.layers.size() == layers_before_isolation &&
            iiSharedCanvas::layerProperties(document.layers.front()).visible == original_visibility,
            "Layer search did not filter the rows without changing the document");
    iiSharedCanvas::layerProperties(document.layers.front()).name = "Changed";
    view->apply_document_change(document, "layer-test", {congregation::native::DocumentChangeKind::name, "layer-blue"});
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(!take(widget(tree, "/retained-row-0").snapshot()).visible,
            "Layer search retained a row after its name stopped matching");
    iiSharedCanvas::layerProperties(document.layers.front()).name = "Other layer";
    view->apply_document_change(document, "layer-test", {congregation::native::DocumentChangeKind::name, "layer-blue"});
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/retained-row-0").snapshot()).visible,
            "Layer search did not restore a newly matching name");
    good(widget(tree, "/layer-name-search-close").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(!model->layer_name_search_active.get() &&
            take(widget(tree, "/retained-row-1").snapshot()).visible &&
            take(widget(tree, "/row-mask-0").snapshot()).visible,
            "Closing layer search did not restore the original rows");
#endif
    selected_mask.clear();
    const auto mask_row = take(widget(tree, "/retained-row-0").snapshot()).bounds;
    const auto mask_x = mask_row.x + congregation::native::Metric::size216 + lvui::design_icon_default_extent / 2;
    const auto mask_y = mask_row.y + mask_row.height / 2;
    good(tree->input({.kind=WidgetInputKind::pointer_down, .x=mask_x, .y=mask_y, .buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up, .x=mask_x, .y=mask_y}));
    require(selected_mask == "layer-test", "Layer row did not select its mask");
    // Unimplemented timeline controls still accept input and provide button
    // feedback without changing the document or dispatching an action.
    const auto idle_frame = model->timeline->state.get().frame;
    const auto idle_timeline_revision = model->timeline->state.revision();
    const auto idle_layer_revision = model->layer_revision.get();
    const auto idle_action = action;
    for (const char* id : {"/layer-lock", "/layer-groups",
                           "/link-layers", "/timeline-snap", "/onion-skin",
                           "/timeline-add-keyframe", "/timeline-remove-keyframe",
                           "/add-motion-keyframe", "/remove-motion-keyframe"}) {
        auto button = widget(tree, id);
        const auto state = take(button.snapshot());
        require(state.enabled, "Placeholder button must remain interactive");
        const auto x = state.bounds.x + state.bounds.width / 2;
        const auto y = state.bounds.y + state.bounds.height / 2;
        for (int repeat = 0; repeat < 3; ++repeat) {
            good(tree->input({.kind=WidgetInputKind::pointer_down, .x=x, .y=y, .buttons=1}));
            require(take(button.snapshot()).pressed, "Placeholder button did not receive the press");
            good(tree->input({.kind=WidgetInputKind::pointer_up, .x=x, .y=y}));
            require(!take(button.snapshot()).pressed, "Placeholder button remained pressed after release");
        }
        good(button.activate());
    }
    require(model->timeline->state.get().frame == idle_frame &&
            model->timeline->state.revision() == idle_timeline_revision &&
            model->layer_revision.get() == idle_layer_revision && action == idle_action,
            "Placeholder button changed application state");
    const auto timeline_frame=take(tree->drawing_snapshot({1999,1080}));
    std::optional<ii::gui::TextRun> layer_text, audio_text;
    const auto find_layer_text=[&](const auto& texts){
        for(const auto& text:texts) {
            if(text.text=="Timeline test layer") layer_text=text;
            if(text.text=="Audio test track") audio_text=text;
        }
    };
    find_layer_text(timeline_frame.texts);
    for(const auto& overlay:timeline_frame.overlays)find_layer_text(overlay.texts);
    const auto layer_origin=take(widget(tree,"/layers").snapshot()).bounds.y;
    require(layer_text && layer_text->bounds.height==13 &&
            std::abs(layer_text->bounds.y-layer_origin-4.5)<0.01,
            "Timeline layer name does not use the Figma body line height and centered alignment");
    require(audio_text && audio_text->bounds.y > layer_text->bounds.y,
            "Audio tracks must be visible as their own timeline rows");
    const auto preview_at = [&](const auto& drawing, int row_index = 0) -> std::shared_ptr<const ii::gui::RasterImage> {
        const auto bounds = take(widget(tree, "/layers").snapshot()).bounds;
        std::shared_ptr<const ii::gui::RasterImage> preview;
        const auto inspect = [&](const auto& images) {
            for (const auto& item : images)
                if (std::abs(item.bounds.x - bounds.x - 32) < .01 &&
                    std::abs(item.bounds.y - bounds.y - 2 - row_index * 22) < .01 &&
                    item.bounds.width == 18 && item.bounds.height == 18) preview = item.image;
        };
        inspect(drawing.images);
        for (const auto& overlay : drawing.overlays) inspect(overlay.images);
        return preview;
    };
    const auto is_color = [&](const auto& drawing, std::uint8_t red, std::uint8_t green) {
        const auto preview = preview_at(drawing);
        if (!preview || preview->width() != 18 || preview->height() != 18) return false;
        const auto rgba = preview->rgba();
        const auto at = (std::size_t(9) * 18 + 9) * 4;
        return rgba[at] == red && rgba[at + 1] == green && rgba[at + 3] == 255;
    };
    require(is_color(timeline_frame, 255, 0), "Timeline row must show its actual frame-zero pixels");
    const auto other = preview_at(timeline_frame, 1);
    require(other && other->rgba()[(std::size_t(9) * 18 + 9) * 4 + 2] == 255,
            "A second layer must show its own content instead of the selected layer");
    model->timeline->scrub(7.0 / 24.0);
    view->refresh_frame(document, 7);
    require(is_color(take(tree->drawing_snapshot({1999,1080})), 0, 255),
            "Timeline preview must follow dynamic layer keyframes");
    // The retained view must use the representable current frame even when a
    // document's unsigned frame count is larger than the view's signed range.
    const auto previous_timing = model->timeline->state.get();
    const auto previous_count = document.timeline.frameCount;
    document.timeline.frameCount = std::numeric_limits<std::uint32_t>::max();
    model->timeline->set_duration(double(document.timeline.frameCount) / previous_timing.rate);
    model->timeline->scrub(7.0 / previous_timing.rate);
    view->refresh_document(document, "layer-test");
    require(is_color(take(tree->drawing_snapshot({1999,1080})), 0, 255),
            "A large document must retain the current timeline preview frame");
    view->refresh_frame(document, 0);
    view->refresh_frame(document, 7);
    require(is_color(take(tree->drawing_snapshot({1999,1080})), 0, 255),
            "Refreshing a large document must use the requested timeline frame");
    document.timeline.frameCount = previous_count;
    model->timeline->set_duration(previous_timing.duration);
    model->timeline->scrub(double(previous_timing.frame) / previous_timing.rate);
    view->refresh_document(document, "layer-test");
    iiSharedCanvas::layerProperties(document.layers.back()).visible = false;
    view->refresh_document(document, "layer-test");
    require(is_color(take(tree->drawing_snapshot({1999,1080})), 0, 255),
            "Hiding a layer must not hide its content preview");
    const auto cached_preview = preview_at(take(tree->drawing_snapshot({1999,1080})));
    view->refresh_frame(document, 8);
    require(preview_at(take(tree->drawing_snapshot({1999,1080}))) == cached_preview,
            "Unchanged frame content must reuse the existing preview");
    std::ranges::fill(std::get<iiSharedCanvas::RasterAsset>(document.assets[1]).pixels.pixels, 0xffff0000U);
    view->refresh_document(document, "layer-test");
    require(is_color(take(tree->drawing_snapshot({1999,1080})), 255, 0),
            "Committed edits must refresh previews even when their asset identity is unchanged");
    // Incremental document changes retain every unaffected preview, including
    // when a different row changes or a shared asset affects multiple rows.
    using congregation::native::DocumentChange;
    using congregation::native::DocumentChangeKind;
    const auto stable_other = preview_at(take(tree->drawing_snapshot({1999,1080})), 1);
    const auto stable_current = preview_at(take(tree->drawing_snapshot({1999,1080})));
    iiSharedCanvas::layerProperties(document.layers.back()).name = "Renamed layer";
    view->apply_document_change(document, "layer-test", {DocumentChangeKind::name, "layer-test"});
    const auto renamed = take(tree->drawing_snapshot({1999,1080}));
    require(preview_at(renamed) == stable_current && preview_at(renamed, 1) == stable_other,
            "A name edit must not recreate any preview");
    bool renamed_visible = false;
    const auto find_renamed = [&](const auto& texts) {
        for (const auto& item : texts) renamed_visible |= item.text == "Renamed layer";
    };
    find_renamed(renamed.texts);
    for (const auto& overlay : renamed.overlays) find_renamed(overlay.texts);
    require(renamed_visible, "A renamed layer did not update its timeline row");
    std::string renamed_id, renamed_value;
    model->renamed = [&](std::string id, std::string value) { renamed_id=std::move(id); renamed_value=std::move(value); };
    require(view->begin_layer_rename(), "The menu could not begin editing the selected layer name");
    require(take(widget(tree,"/rename-layer").snapshot()).opened, "The existing rename input was not opened");
    good(tree->input({.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::select_all}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::text, .text="Menu name"}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::enter}));
    require(renamed_id=="layer-test" && renamed_value=="Menu name", "Rename input did not commit to the selected layer");
    require(view->begin_layer_rename(), "Cannot prepare a pending rename");
    view->select_layer("layer-blue");
    require(!take(widget(tree,"/rename-layer").snapshot()).opened, "Changing layer left a stale rename input active");
    view->select_layer("layer-test");
    std::ranges::fill(std::get<iiSharedCanvas::RasterAsset>(document.assets[1]).pixels.pixels, 0xff00ff00U);
    view->apply_document_change(document, "layer-test", {DocumentChangeKind::pixels, "layer-test", "asset-next"});
    const auto painted = take(tree->drawing_snapshot({1999,1080}));
    require(is_color(painted, 0, 255) && preview_at(painted) != stable_current &&
            preview_at(painted, 1) == stable_other,
            "A pixel edit must refresh only the affected preview");
    const auto after_paint = preview_at(painted);
    view->select_layer("layer-blue");
    const auto selected = take(tree->drawing_snapshot({1999,1080}));
    require(preview_at(selected) == after_paint && preview_at(selected, 1) == stable_other,
            "Selection must preserve both previews");
    view->select_layer("layer-test");
    require(view->begin_layer_rename(), "Cannot prepare a document replacement rename");
    view->refresh_document(document,"layer-test");
    require(!take(widget(tree,"/rename-layer").snapshot()).opened, "Replacing the document left a stale rename input active");

    const auto keyframe_icon=take(lvui::native::design_icon_image_for_logical_size<ii::gui::CachedSvgDecoder>("keyframe"));
    std::vector<ii::gui::Rect> keyframes;
    const auto find_keyframes=[&](const auto& images){
        for(const auto& image:images)if(image.image==keyframe_icon)keyframes.push_back(image.bounds);
    };
    find_keyframes(timeline_frame.images);
    for(const auto& overlay:timeline_frame.overlays)find_keyframes(overlay.images);
    std::ranges::sort(keyframes,{},&ii::gui::Rect::x);
    const auto layer_bounds=take(widget(tree,"/layers").snapshot()).bounds;
    const auto ruler_bounds=take(widget(tree,"/timeline-ruler").snapshot()).bounds;
    const auto timeline_state=model->timeline->state.get();
    const auto ticks=std::clamp(int(std::round(timeline_state.duration*timeline_state.rate)),1,1000);
    const double cell=(ruler_bounds.width-416.)/ticks;
    require(keyframes.size()==2,"Timeline did not draw both keyframes using the LVUI icon");
    for(std::size_t i=0;i<keyframes.size();++i){
        const auto expected_x=layer_bounds.x+416.+cell*(i==0?.5:7.5)-9.;
        require(keyframes[i].width==18&&keyframes[i].height==18&&
                std::abs(keyframes[i].x-expected_x)<.05&&std::abs(keyframes[i].y-layer_bounds.y-2)<.05,
                "Timeline keyframe did not use the Figma LVUI icon size and centered cell placement");
    }
    // Structural changes retain previews of existing rows. Shared assets
    // invalidate every visible reference, not only the edited layer.
    const auto before_structure = take(tree->drawing_snapshot({1999,1080}));
    const auto existing_preview = preview_at(before_structure, 0);
    const auto existing_other = preview_at(before_structure, 1);
    document.layers.emplace_back(iiSharedCanvas::StaticBitmapLayer{
        {"layer-alias", "Shared content"}, iiSharedCanvas::StaticBitmapContent{"asset-next"}});
    view->apply_document_change(document, "layer-test", {DocumentChangeKind::structure});
    const auto added = take(tree->drawing_snapshot({1999,1080}));
    require(preview_at(added, 1) == existing_preview && preview_at(added, 2) == existing_other,
            "Adding a layer must retain existing previews");
    const auto alias_before = preview_at(added, 0);
    std::ranges::fill(std::get<iiSharedCanvas::RasterAsset>(document.assets[1]).pixels.pixels, 0xff0000ffU);
    view->apply_document_change(document, "layer-test", {DocumentChangeKind::pixels, "layer-test", "asset-next"});
    const auto shared = take(tree->drawing_snapshot({1999,1080}));
    require(preview_at(shared, 0) != alias_before && preview_at(shared, 1) != existing_preview &&
            preview_at(shared, 2) == existing_other,
            "A shared asset edit must refresh both references and retain unrelated previews");
    document.layers.pop_back();
    view->apply_document_change(document, "layer-test", {DocumentChangeKind::structure});
    const auto removed = take(tree->drawing_snapshot({1999,1080}));
    require(preview_at(removed, 0) == preview_at(shared, 1) && preview_at(removed, 1) == existing_other,
            "Removing a layer must retain surviving previews");
    std::string clicked_layer;
    model->selected = [&](std::string key) { clicked_layer = std::move(key); };
    const auto layer_hit = take(widget(tree, "/layers").snapshot()).bounds;
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,
                      .x=layer_hit.x+100, .y=layer_hit.y+11, .buttons=1}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,
                      .x=layer_hit.x+100, .y=layer_hit.y+11}));
    require(clicked_layer == "layer-test", "Retained timeline row intercepted layer selection");
    std::string modified_layer;
    bool modified_shift=false, modified_toggle=false;
    std::vector<std::string> modified_rows;
    model->layer_selection_requested = [&](std::string id, bool shift, bool toggle, std::vector<std::string> rows) {
        modified_layer=std::move(id); modified_shift=shift; modified_toggle=toggle; modified_rows=std::move(rows);
    };
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,
                      .x=layer_hit.x+100, .y=layer_hit.y+11, .control=true, .buttons=1}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,
                      .x=layer_hit.x+100, .y=layer_hit.y+11, .control=true}));
    require(modified_layer=="layer-test" && !modified_shift && modified_toggle &&
            std::ranges::find(modified_rows,"layer-test")!=modified_rows.end() &&
            std::ranges::find(modified_rows,"layer-blue")!=modified_rows.end(),
            "Timeline did not forward modifier selection and visible layer order");
    model->layer_selection_requested = {};
    // Group rows must remain selectable independently from their descendant
    // layers; disclosure changes only the window's presentation state.
    auto grouped = document;
    // The earlier rename test deliberately changed this same fixture.
    iiSharedCanvas::layerProperties(grouped.layers.back()).name = "Timeline test layer";
    require(grouped.relations.groups.insert({"panel-group", "Panel Group", ""}) &&
            grouped.relations.groups.insert({"panel-child", "Panel Child", "panel-group"}) &&
            grouped.relations.groups.insert({"panel-empty", "Panel Empty", "panel-group"}) &&
            grouped.relations.groups.assign("layer-blue", "panel-group") &&
            grouped.relations.groups.assign("layer-test", "panel-child"), "Cannot construct panel group fixture");
    const auto untouched_groups = grouped.relations.groups;
    std::string clicked_group;
    std::string visibility_group;
    bool requested_visibility = true;
    model->group_selection_requested = [&](std::string id) { clicked_group=std::move(id); };
    model->group_visibility_requested = [&](std::string id, bool visible) {
        visibility_group=std::move(id); requested_visibility=visible;
    };
    view->refresh_document(grouped, "layer-test");
    const auto group_texts = [&] {
        const auto drawing = take(tree->drawing_snapshot({1999,1080}));
        std::vector<std::pair<std::string, float>> texts;
        for (const auto& text : drawing.texts) texts.emplace_back(text.text, text.bounds.y);
        for (const auto& overlay : drawing.overlays)
            for (const auto& text : overlay.texts) texts.emplace_back(text.text, text.bounds.y);
        return texts;
    };
    const auto text_y = [](const auto& texts, std::string_view text) {
        const auto found=std::ranges::find_if(texts,[&](const auto& value){return value.first==text;});
        return found==texts.end() ? -1.f : found->second;
    };
    const auto expanded = group_texts();
    require(text_y(expanded,"Panel Group")>=0 && text_y(expanded,"Panel Child")>text_y(expanded,"Panel Group") &&
            text_y(expanded,"Timeline test layer")>text_y(expanded,"Panel Child") &&
            text_y(expanded,"Other layer")>text_y(expanded,"Timeline test layer") &&
            text_y(expanded,"Panel Empty")>text_y(expanded,"Other layer"),
            "Timeline did not display nested and empty groups in stack order");
    const auto group_bounds=take(widget(tree,"/retained-row-0").snapshot()).bounds;
    const auto click_group = [&](double x, double y) {
        good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,.x=x,.y=y,.buttons=1}));
        good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,.x=x,.y=y}));
    };
    click_group(group_bounds.x+110,group_bounds.y+group_bounds.height/2);
    require(clicked_group=="panel-group", "Group row did not forward its identity");
    click_group(group_bounds.x+10,group_bounds.y+group_bounds.height/2);
    require(visibility_group=="panel-group" && !requested_visibility,
            "Group visibility control did not forward the requested state");
    click_group(group_bounds.x+28,group_bounds.y+group_bounds.height/2);
    const auto collapsed = group_texts();
    require(text_y(collapsed,"Panel Group")>=0 && text_y(collapsed,"Panel Child")<0 &&
            text_y(collapsed,"Timeline test layer")<0 && text_y(collapsed,"Panel Empty")<0 &&
            grouped.relations.groups==untouched_groups,
            "Collapsing a group changed the document or left descendants visible");
    good(widget(tree,"/row-collapsed-0").activate());
    require(text_y(group_texts(),"Panel Child")>=0, "Group disclosure did not reopen its descendants");
    const auto child_bounds=take(widget(tree,"/retained-row-1").snapshot()).bounds;
    click_group(child_bounds.x+120,child_bounds.y+child_bounds.height/2);
    require(clicked_group=="panel-child", "Nested group could not be selected");
    const auto empty_bounds=take(widget(tree,"/retained-row-4").snapshot()).bounds;
    click_group(empty_bounds.x+120,empty_bounds.y+empty_bounds.height/2);
    require(clicked_group=="panel-empty", "An empty group could not be selected");
    std::string modified_group;
    bool group_shift=false,group_toggle=false;
    std::vector<std::string> group_rows;
    model->group_node_selection_requested=[&](std::string id,bool shift,bool toggle,std::vector<std::string> rows) {
        modified_group=std::move(id);group_shift=shift;group_toggle=toggle;group_rows=std::move(rows);
    };
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,.x=group_bounds.x+110,
        .y=group_bounds.y+group_bounds.height/2,.shift=true,.control=true,.buttons=1}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,.x=group_bounds.x+110,
        .y=group_bounds.y+group_bounds.height/2}));
    require(modified_group=="panel-group" && group_shift && group_toggle &&
            std::ranges::find(group_rows,"panel-child")!=group_rows.end() &&
            std::ranges::find(group_rows,"layer-test")!=group_rows.end(),
            "Group selection did not forward modifiers and visible layer/group rows");
    model->selected_group_ids.set({"panel-group","panel-empty"});
    (void)take(tree->drawing_snapshot({1999,1080}));
    model->selected_group_ids.set({});
    model->group_node_selection_requested = {};
    model->group_selection_requested = {};
    model->group_visibility_requested = {};
    view->refresh_document(document,"layer-test");
    // Exercise the real keyed folder rows, including a return to the asset panel.
    const auto asset_fixture = std::filesystem::path(argv[1]).parent_path() / "tests" /
        ("asset-tree-ui-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct FixtureCleanup { std::filesystem::path path; ~FixtureCleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } fixture_cleanup{asset_fixture};
    std::filesystem::create_directories(asset_fixture / "Folder");
    std::ofstream(asset_fixture / "Folder" / "sample.png") << "fixture";
    std::ofstream(asset_fixture / "other.png") << "fixture";
    for (int i = 0; i < 180; ++i)
        std::ofstream(asset_fixture / ("bulk-" + std::to_string(i) + ".png")) << "fixture";
    model->asset_root.set(asset_fixture.string());
    good(widget(tree, "/option-2").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto asset_nodes = take(tree->snapshots());
    const auto asset_label = [&](std::string_view name) -> ii::gui::WidgetSnapshot {
        const auto it = std::ranges::find_if(asset_nodes, [&](const auto& node) { return node.text == name && node.visible; });
        if (it == asset_nodes.end()) throw std::runtime_error("Asset Library label missing: " + std::string(name));
        return *it;
    };
    require(std::abs(asset_label("Directories").bounds.y - asset_label("Asset Library").bounds.y - 116) < .1,
            "Asset Library controls and directories differ from Figma vertical geometry");
    const auto source_selector = widget(tree, "/asset-source");
    good(take(source_selector.content_item("control")).activate());
    good(take(source_selector.content_item("option-1")).activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/asset-list-scroll").snapshot()).bounds.height > 0,
            "Asset Library scroll area has no usable height");
    const auto asset_entry = [&](std::string_view label) {
        const auto nodes = take(tree->snapshots());
        const auto it = std::ranges::find_if(nodes, [&](const auto& node) {
            return node.id.ends_with("/asset-entry") && node.accessibility_name == label;
        });
        if (it == nodes.end()) throw std::runtime_error("Asset row not found: " + std::string(label));
        return take(tree->find(it->id));
    };
    (void)asset_entry("  bulk-179.png");
    const auto folder_snapshot = take(asset_entry("▸ Folder").snapshot());
    require(std::abs(folder_snapshot.bounds.width - 336) < .1 && std::abs(folder_snapshot.bounds.height - 22) < .1,
            "Asset folder is not a full-width Figma Mini list item");
    const auto retained_id = take(asset_entry("  other.png").snapshot()).id;
    require(std::abs(take(asset_entry("  bulk-0.png").snapshot()).bounds.y -
                     take(asset_entry("▸ Folder").snapshot()).bounds.y - 26) < .01,
            "Asset directory rows lost the designed 22 pt height and 4 pt spacing");
    good(asset_entry("▸ Folder").activate());
    std::filesystem::path inserted_asset;
    model->asset_inserted = [&](const auto& path) { inserted_asset = path; };
    good(asset_entry("    sample.png").activate());
    require(inserted_asset == asset_fixture / "Folder/sample.png", "Society image insertion was disconnected");
    require(take(asset_entry("  other.png").snapshot()).id == retained_id,
            "Opening a folder rebuilt an unrelated asset row");
    good(widget(tree, "/asset-list-scroll").set_scroll_offset(300));
    const auto asset_scroll_before = take(widget(tree, "/asset-list-scroll").snapshot()).scroll_offset;
    require(asset_scroll_before > 0, "Asset fixture did not scroll");
    good(widget(tree, "/option-0").activate());
    require(std::ranges::none_of(take(tree->snapshots()), [](const auto& node) {
        return node.id.ends_with("/asset-entry");
    }), "Inactive asset rows were not released");
    good(widget(tree, "/option-2").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(std::abs(take(widget(tree, "/asset-list-scroll").snapshot()).scroll_offset - asset_scroll_before) < .1,
            "Asset Library scroll position was not restored after switching panels");
    const auto switch_asset_source = [&](int index) {
        const auto selector = widget(tree, "/asset-source");
        good(take(selector.content_item("control")).activate());
        good(take(selector.content_item(index == 0 ? "option-0" : "option-1")).activate());
        (void)take(tree->drawing_snapshot({1999,1080}));
    };
    switch_asset_source(0);
    switch_asset_source(1);
    require(std::abs(take(widget(tree, "/asset-list-scroll").snapshot()).scroll_offset - asset_scroll_before) < .1,
            "Asset Library did not restore the source-specific scroll position");
    const auto switch_without_frame = [&](int index) {
        const auto selector = widget(tree, "/asset-source");
        good(take(selector.content_item("control")).activate());
        good(take(selector.content_item(index == 0 ? "option-0" : "option-1")).activate());
    };
    switch_without_frame(0);
    switch_without_frame(1);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(std::abs(take(widget(tree, "/asset-list-scroll").snapshot()).scroll_offset - asset_scroll_before) < .1,
            "Rapid source switches lost the saved scroll position");
    (void)asset_entry("    sample.png");
    good(asset_entry("▾ Folder").activate());
    require(std::ranges::none_of(take(tree->snapshots()), [](const auto& node) {
        return node.id.ends_with("/asset-entry") && node.accessibility_name == "    sample.png";
    }), "Closing an asset folder did not hide its child");
    good(widget(tree, "/option-4").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto channel_button = take(widget(tree, "/inspector-action").snapshot());
    if (!(std::abs(channel_button.bounds.width - 106) < .1 && std::abs(channel_button.bounds.height - 22) < .1))
        throw std::runtime_error("Create channel dimensions: " + std::to_string(channel_button.bounds.width) +
                                 " × " + std::to_string(channel_button.bounds.height));
    const auto channel_slider = take(widget(tree, "/inspector-sample-slider").snapshot());
    if (!(std::abs(channel_slider.value - 0.5) < .001 && std::abs(channel_slider.bounds.width - 320) < .1))
        throw std::runtime_error("Channels slider sample differs from Figma: value=" + std::to_string(channel_slider.value) +
                                 " width=" + std::to_string(channel_slider.bounds.width));
    good(widget(tree, "/option-1").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto generation_segment = take(widget(tree, "/generation-mode").snapshot()).bounds;
    require(std::abs(generation_segment.width - 106) < .1 && std::abs(generation_segment.height - 22) < .1,
            "Generation mode segment differs from Figma geometry");
    const auto generation_nodes = take(tree->snapshots());
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/inspector-choice") && node.text == "Inpaint selection" &&
                       node.enabled && std::abs(node.bounds.width - 125) < .1;
            }), "Generation selector did not use its Figma width");
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/generation-toggle") && node.enabled && std::abs(node.bounds.width - 38) < .1;
            }), "Generation mask controls are not designed toggle switches");
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/generation-toggle") && node.accessibility_name == "Preserve outside" && node.checked && node.enabled;
            }), "The Preserve outside design example should use its default on state");
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/generation-toggle") && node.accessibility_name == "Invert mask" && !node.checked && node.enabled;
            }), "The Invert mask design example should use its default off state");
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/generation-action") && node.text == "Generate" && node.enabled;
            }), "Generation action is missing its designed button");
    require(std::ranges::any_of(generation_nodes, [](const auto& node) {
                return node.id.ends_with("/inspector-input") && std::abs(node.bounds.width - 206) < .1;
            }), "Generation parameters lost the designed input width");
    good(widget(tree, "/generation-prompt").focus());
    good(tree->input({.kind=ii::gui::WidgetInputKind::text, .text="A castle"}));
    require(take(widget(tree, "/generation-prompt").text_content({0, 8})).text == "A castle",
            "Generation prompt did not accept text");
    good(widget(tree, "/generation-negative-prompt").focus());
    good(tree->input({.kind=ii::gui::WidgetInputKind::text, .text="noise"}));
    good(widget(tree, "/generation-video").activate());
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Camera motion 1"; }),
            "Video mode did not show the designed camera fields");
    good(widget(tree, "/option-3").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto brush_nodes = take(tree->snapshots());
    require(std::ranges::count_if(brush_nodes, [](const auto& node) { return node.id.ends_with("/brush-study-preview"); }) == 30,
            "Brush Library did not mount the 30 Figma study previews");
    require(std::ranges::count_if(brush_nodes, [](const auto& node) {
                return node.id.ends_with("/brush-study-item") && node.enabled &&
                       std::abs(node.bounds.width - 246) < .1 && std::abs(node.bounds.height - 17) < .1;
            }) == 30, "Brush studies did not use the designed Mini list item geometry");
    require(std::ranges::any_of(brush_nodes, [](const auto& node) { return node.text == "Stroke previews are design studies"; }),
            "Brush studies were not identified as design examples");
    require(std::ranges::any_of(brush_nodes, [](const auto& node) {
                return node.text == "Brush Library" && node.font_size == congregation::native::Metric::textBody;
            }), "Brush Library title did not use the designed typography");
    const auto brush_label = [&](std::string_view name) -> ii::gui::WidgetSnapshot {
        const auto it = std::ranges::find_if(brush_nodes, [&](const auto& node) { return node.text == name && node.visible; });
        if (it == brush_nodes.end()) throw std::runtime_error("Brush Library label missing: " + std::string(name));
        return *it;
    };
    require(std::abs(brush_label("Round").bounds.y - brush_label("Brush Library").bounds.y - 145) < .1,
            "Brush Library controls and first group differ from Figma vertical geometry");
    require(std::abs(take(widget(tree, "/brush-study-search").snapshot()).bounds.width - 206) < .01 &&
            std::abs(take(widget(tree, "/brush-study-source").snapshot()).bounds.width - 97) < .01,
            "Brush Library controls lost their Figma widths");
    // User presets are data-backed and selectable; the 30 design studies above
    // remain separate. Updating the retained model must update an already mounted view.
    auto saved_brush = std::make_shared<congregation::ui::SavedBrushChoice>(
        "brush-1", "Saved sample", 7, model->saved_brushes->request);
    model->saved_brushes->entries.set({saved_brush});
    model->saved_brushes->has_entries.set(true);
    const auto saved_drawing = take(tree->drawing_snapshot({1999,1080}));
    const auto saved_row = widget(tree, "/saved-brush-item");
    const auto saved_snapshot = take(saved_row.snapshot());
    const auto contains_saved = [](const auto& texts) {
        return std::ranges::any_of(texts, [](const auto& text) { return text.text == "Saved sample"; });
    };
    const bool saved_text_drawn = contains_saved(saved_drawing.texts) ||
        std::ranges::any_of(saved_drawing.overlays, [&](const auto& overlay) { return contains_saved(overlay.texts); });
    require(saved_snapshot.accessibility_name == "Saved sample" && saved_text_drawn,
            "The saved brush was not rendered or exposed accessibly by the library");
    good(saved_row.activate());
    const auto brush_request = model->saved_brushes->request->get();
    require(brush_request.id == "brush-1" && brush_request.generation == 7 && brush_request.sequence == 1,
            "Activating a saved brush did not publish its identity and catalog revision");
    good(saved_row.activate());
    require(model->saved_brushes->request->get().sequence == 2,
            "Repeated activation of one saved brush did not publish a new request");
    model->saved_brushes->has_entries.set(false);
    model->saved_brushes->entries.set({});
    good(widget(tree, "/option-4").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto channels_nodes = take(tree->snapshots());
    const auto channel_text = [&](std::string_view label) -> ii::gui::WidgetSnapshot {
        const auto it = std::ranges::find_if(channels_nodes, [&](const auto& node) { return node.visible && node.text == label; });
        if (it == channels_nodes.end()) throw std::runtime_error("A Channels design label is missing");
        return *it;
    };
    const auto channels_title = channel_text("Channels");
    const auto channels_section = channel_text("Color channels");
    const auto composite_row = channel_text("RGB composite");
    const auto red_row = channel_text("Red");
    require(channels_title.font_size == congregation::native::Metric::textBody &&
            channels_section.font_size == congregation::native::Metric::textBody &&
            composite_row.font_size == congregation::native::Metric::textDescription,
            "Common inspector typography differs from Figma");
    require(std::abs(channels_section.bounds.y - channels_title.bounds.y - 29) < .1,
            "Channels first section is displaced from the Figma layout");
    require(std::abs(red_row.bounds.y - composite_row.bounds.y - congregation::native::Metric::textDescriptionLineHeight - congregation::native::Metric::space8) < .1,
            "Common inspector rows do not have the designed spacing");
    good(widget(tree, "/option-6").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(std::ranges::none_of(take(tree->snapshots()), [](const auto& node) {
                return node.visible && node.text == "Design example";
            }), "Comments contains a banner absent from Figma");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) {
                return node.visible && node.text == "2 replies";
            }), "Comments design example did not mount");
    const auto comment_fields = take(tree->snapshots());
    require(std::ranges::count_if(comment_fields, [](const auto& node) {
                return node.id.ends_with("/inspector-input") && node.enabled && node.read_only && std::abs(node.bounds.width - 206) < .01;
            }) == 2, "Comment fields must retain Figma appearance and remain read only");
    good(widget(tree, "/option-8").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    for (char letter = 'A'; letter <= 'X'; ++letter) {
        const auto sample = widget(tree, std::string("/glyph-sample-") + letter);
        require(take(sample.snapshot()).visible, "Glyph design sample did not mount");
    }
    const auto glyph_a = take(widget(tree, "/glyph-sample-A").snapshot()).bounds;
    const auto glyph_cell = take(widget(tree, "/glyph-cell-A").snapshot()).bounds;
    require(std::abs(glyph_cell.width - 48) < .1 && std::abs(glyph_cell.height - 40) < .1 &&
            std::abs((glyph_a.x + glyph_a.width / 2) - (glyph_cell.x + glyph_cell.width / 2)) < .1 &&
            std::abs((glyph_a.y + glyph_a.height / 2) - (glyph_cell.y + glyph_cell.height / 2)) < .1,
            "Glyph sample cell does not match the centered Figma geometry");
    require(std::abs(take(widget(tree, "/glyph-family-row").snapshot()).bounds.height - 20) < .1 &&
            std::abs(take(widget(tree, "/glyph-style-row").snapshot()).bounds.height - 20) < .1,
            "Glyph font selectors lost their Figma row height");
    const auto glyph_insert = take(widget(tree, "/glyph-insert").snapshot());
    require(std::abs(glyph_insert.bounds.width - 87) < .1 && std::abs(glyph_insert.bounds.height - 22) < .1,
            "Glyph insert action differs from the Figma button size");
    const auto glyph_search = take(widget(tree, "/glyph-search").snapshot());
    require(glyph_search.enabled && glyph_search.read_only && std::abs(glyph_search.bounds.width - 206) < .1,
            "Glyph search does not match the designed read-only input");
    const auto glyph_drawing = take(tree->drawing_snapshot({1999,1080}));
    bool glyph_placeholder = false;
    const auto find_glyph_placeholder = [&](const auto& texts) {
        glyph_placeholder |= std::ranges::any_of(texts, [](const auto& text) { return text.text == "Search glyphs"; });
    };
    find_glyph_placeholder(glyph_drawing.texts);
    for (const auto& overlay : glyph_drawing.overlays) find_glyph_placeholder(overlay.texts);
    require(glyph_placeholder, "Glyph search placeholder is not drawn");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "U+0041"; }),
            "Glyph selection design example is missing");
    require(take(widget(tree, "/glyph-insert").snapshot()).enabled,
            "Glyph insertion must use the Figma default appearance");
    good(widget(tree, "/option-14").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(std::abs(take(widget(tree, "/navigator-sample").snapshot()).bounds.y -
                     take(widget(tree, "/navigator-inspector").snapshot()).bounds.y - 58) < .1,
            "Navigator preview is displaced from the Figma layout");
    require(take(widget(tree, "/navigator-sample").snapshot()).bounds.width > 0,
            "Navigator sample did not mount");
    require(std::abs(take(widget(tree, "/navigator-rotation").snapshot()).bounds.width - 206) < .1 &&
            std::abs(take(widget(tree, "/navigator-flip").snapshot()).bounds.width - 59) < .1,
            "Navigator controls lost their Figma widths");
    require(std::abs(take(widget(tree, "/navigator-flip-row").snapshot()).bounds.height - 20) < .1,
            "Navigator flip selector row height differs from Figma");
    model->zoom.set("42%");
    require(take(widget(tree, "/navigator-zoom").snapshot()).text == "42%",
            "Navigator zoom did not observe the current canvas zoom");
    action = congregation::ui::Action::quit;
    good(widget(tree, "/navigator-fit").activate());
    require(action == congregation::ui::Action::fit, "Navigator fit did not invoke the existing fit action");
    std::string navigator_command;
    auto previous_command = model->command;
    model->command = [&](std::string name) { navigator_command = std::move(name); };
    good(widget(tree, "/navigator-reset").activate());
    require(navigator_command == "reset-view", "Navigator reset did not invoke the existing view command");
    model->command = std::move(previous_command);
    good(widget(tree, "/option-10").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(std::abs(take(widget(tree, "/histogram-sample").snapshot()).bounds.y -
                     take(widget(tree, "/histogram-inspector").snapshot()).bounds.y - 58) < .1,
            "Histogram preview is displaced from the Figma layout");
    require(take(widget(tree, "/histogram-sample").snapshot()).bounds.width > 0,
            "Histogram sample did not mount");
    require(take(widget(tree, "/histogram-channel").snapshot()).enabled,
            "Histogram selector must use the Figma default appearance");
    require(std::abs(take(widget(tree, "/histogram-channel").snapshot()).bounds.width - 53) < .1 &&
            std::abs(take(widget(tree, "/histogram-source").snapshot()).bounds.width - 125) < .1 &&
            std::abs(take(widget(tree, "/histogram-display").snapshot()).bounds.width - 64) < .1,
            "Histogram selector widths differ from Figma");
    good(widget(tree, "/option-9").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree, "/gradient-inspector-preview").snapshot()).bounds.width > 0,
            "Gradient preview did not mount");
    require(std::abs(take(widget(tree, "/gradient-inspector-preset").snapshot()).bounds.width - 185) < .1 &&
            std::abs(take(widget(tree, "/gradient-inspector-type").snapshot()).bounds.width - 64) < .1 &&
            std::abs(take(widget(tree, "/gradient-inspector-angle").snapshot()).bounds.width - 206) < .1,
            "Gradient control widths differ from Figma");
    require(std::abs(take(widget(tree, "/gradient-preset-row").snapshot()).bounds.height - 20) < .1 &&
            std::abs(take(widget(tree, "/gradient-type-row").snapshot()).bounds.height - 20) < .1,
            "Gradient selector row heights differ from Figma");
    const auto stop_count = model->gradient_settings->stops().size();
    good(widget(tree, "/gradient-inspector-add").activate());
    require(model->gradient_settings->stops().size() == stop_count + 1,
            "Gradient inspector did not modify the canonical stops");
    const auto gradient_type = widget(tree, "/gradient-inspector-type");
    good(take(gradient_type.content_item("control")).activate());
    good(take(gradient_type.content_item("option-1")).activate());
    require(model->gradient_settings->kind() == iiSharedCanvas::GradientKind::Radial,
            "Gradient inspector type did not update canonical settings");
    for (int index = 0; index < static_cast<int>(congregation::native::inspector_segments.size()); ++index) {
        const std::string panel = index == 0 ? "/tool-detail" : index == 2 ? "/asset-detail" :
            index == 18 ? "/document-detail" : "/inspector-state-" + std::to_string(index);
        good(widget(tree,"/option-" + std::to_string(index)).activate());
        require(model->option_tab.get()==index && take(widget(tree,panel).snapshot()).visible,
                "Inspector segment did not show its matching panel");
    }
    // A saved pattern is real catalog data, independent of the inspector's
    // design examples. The view can only request a checked owner operation.
    good(widget(tree, "/option-17").activate());
    auto saved_pattern = std::make_shared<congregation::ui::SavedPatternChoice>(
        "pattern-1", "Saved pattern", 7, model->saved_patterns->select_request);
    model->saved_patterns->entries.set({saved_pattern});
    model->saved_patterns->has_entries.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto pattern_row = widget(tree, "/saved-pattern-item");
    require(take(pattern_row.snapshot()).accessibility_name == "Saved pattern" &&
            !take(widget(tree, "/apply-saved-pattern").snapshot()).enabled,
            "Saved pattern was not accessible or could be applied before selection");
    good(pattern_row.activate());
    const auto pattern_request = model->saved_patterns->select_request->get();
    require(pattern_request.id == "pattern-1" && pattern_request.generation == 7 && pattern_request.sequence == 1,
            "Selecting a saved pattern did not request the correct catalog generation");
    model->saved_patterns->selected_id.set("pattern-1");
    model->saved_patterns->selected_generation.set(7);
    model->saved_patterns->has_selection.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    good(widget(tree, "/apply-saved-pattern").activate());
    const auto applied_pattern = model->saved_patterns->apply_request->get();
    require(applied_pattern.id == "pattern-1" && applied_pattern.generation == 7 && applied_pattern.sequence == 1,
            "Applying a saved pattern did not publish a checked request");
    model->saved_patterns->has_selection.set(false);
    model->saved_patterns->has_entries.set(false);
    model->saved_patterns->entries.set({});
    // User-defined vector shapes use their own catalog generation and never
    // turn the inspector's built-in example rows into saved user data.
    good(widget(tree, "/option-19").activate());
    auto saved_shape = std::make_shared<congregation::ui::SavedShapeChoice>(
        "shape-1", "Saved shape", 9, model->saved_shapes->select_request);
    model->saved_shapes->entries.set({saved_shape});
    model->saved_shapes->has_entries.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto shape_row = widget(tree, "/saved-shape-item");
    require(take(shape_row.snapshot()).accessibility_name == "Saved shape" &&
            !take(widget(tree, "/insert-saved-shape").snapshot()).enabled,
            "Saved shape was not accessible or could be inserted before selection");
    good(shape_row.activate());
    const auto shape_request = model->saved_shapes->select_request->get();
    require(shape_request.id == "shape-1" && shape_request.generation == 9 && shape_request.sequence == 1,
            "Selecting a saved shape did not request the correct catalog generation");
    model->saved_shapes->selected_id.set("shape-1");
    model->saved_shapes->selected_generation.set(9);
    model->saved_shapes->has_selection.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    good(widget(tree, "/insert-saved-shape").activate());
    const auto inserted_shape = model->saved_shapes->apply_request->get();
    require(inserted_shape.id == "shape-1" && inserted_shape.generation == 9 && inserted_shape.sequence == 1,
            "Inserting a saved shape did not publish a checked request");
    model->saved_shapes->has_selection.set(false);
    model->saved_shapes->has_entries.set(false);
    model->saved_shapes->entries.set({});
    good(widget(tree, "/option-9").activate());
    require(model->gradient_settings->kind() == iiSharedCanvas::GradientKind::Radial &&
            std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Stop 3"; }),
            "Gradient inspector did not restore the actual settings after eviction");
    // Generation was evicted while traversing the other panels; it must mount
    // successfully when revisited after the bounded cache releases its widgets.
    good(widget(tree, "/option-1").activate());
    require(model->option_tab.get() == 1 && take(widget(tree, "/inspector-state-1").snapshot()).visible,
            "An evicted inspector panel did not reopen");
    require(take(widget(tree, "/generation-prompt").text_content({0, 8})).text == "A castle",
            "Generation prompt did not survive panel eviction");
    require(take(widget(tree, "/generation-negative-prompt").text_content({0, 5})).text == "noise",
            "Negative prompt did not survive panel eviction");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Camera motion 1"; }),
            "Video mode did not survive panel eviction");
    good(widget(tree, "/generation-image").activate());
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Inpaint details"; }),
            "Image mode did not restore the designed inpaint fields");
    model->title.set("Fixture document");
    model->document_info.set("2048 × 1024 · RGB / 8-bit · sRGB");
    good(widget(tree, "/option-18").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto document_segment = take(widget(tree, "/document-properties-mode").snapshot()).bounds;
    require(std::abs(document_segment.width - 222) < .1 && std::abs(document_segment.height - 22) < .1,
            "Document Properties segment differs from Figma geometry");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "File"; }),
            "Document information fields were not shown");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Fixture document"; }),
            "Document information did not show the actual document name");
    const auto check_document_spacing = [&](std::string_view first, std::string_view second) {
        (void)take(tree->drawing_snapshot({1999,1080}));
        const auto nodes = take(tree->snapshots());
        const auto locate = [&](std::string_view text) {
            auto it = std::ranges::find_if(nodes, [&](const auto& node) { return node.text == text && node.visible; });
            if (it == nodes.end()) throw std::runtime_error("Document properties design row is missing");
            return it->bounds;
        };
        const auto a = locate(first), b = locate(second);
        require(std::abs(b.y - a.y - 18) < .1, "Document property rows do not have the Figma six-point gap");
    };
    check_document_spacing("File alias name", "Native format");
    good(widget(tree, "/document-contents").activate());
    check_document_spacing("Canvas mode", "Pixel dimensions");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Pixel dimensions"; }),
            "Document contents fields were not shown");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "2048 × 1024"; }),
            "Document contents did not show the actual pixel dimensions");
    model->document_info.set("800 × 600 · RGB / 8-bit · sRGB");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "800 × 600"; }),
            "Document dimensions did not follow the document state");
    auto document_scroll = take(widget(tree, "/document-detail").content_item("designed-inspector-scroll"));
    good(document_scroll.set_scroll_offset(5000));
    require(take(document_scroll.snapshot()).scroll_offset > 0,
            "Document contents fields cannot be scrolled");
    good(widget(tree, "/document-storage").activate());
    check_document_spacing("Document ready", "Unsaved changes");
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Document file path"; }),
            "Document storage fields were not shown");
    for (int index : {3, 4, 5, 6, 7}) good(widget(tree, "/option-" + std::to_string(index)).activate());
    good(widget(tree, "/option-18").activate());
    require(std::ranges::any_of(take(tree->snapshots()), [](const auto& node) { return node.text == "Document file path"; }),
            "Document storage selection did not survive panel eviction");
    good(widget(tree,"/option-0").activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree,"/color-alpha").snapshot()).bounds.width==336,
            "Color opacity width does not follow the Figma panel padding");
    good(model->set_current_color({.2,.4,.6,.5}));
    require(take(widget(tree,"/color-hue").snapshot()).accessibility_description=="#33669980",
            "Detail color surface did not follow the shared color");
    const auto prior=model->timeline->state.get().frame;
    good(widget(tree,"/next-frame").activate());
    require(model->timeline->state.get().frame>prior,"Timeline transport did not advance a frame");
    const auto timeline_revision=model->timeline->state.revision();
    const auto layers_revision=model->layer_revision.get();
    view->select_layer("selection-only");
    require(model->timeline->state.revision()==timeline_revision && model->layer_revision.get()==layers_revision,
            "Changing the selected layer mutated timeline or layer data");
    // A short window must be able to reach the last of all 21 panel states.
    good(host.set_extent({1999, 350}));
    (void)take(tree->drawing_snapshot({1999, 350}));
    auto rail_scroll = widget(tree, "/inspector-rail-scroll");
    const auto rail_start = take(rail_scroll.snapshot());
    good(tree->input({.kind=WidgetInputKind::scroll, .x=rail_start.bounds.x+10,
                      .y=rail_start.bounds.y+30, .scroll_y=40}));
    require(take(rail_scroll.snapshot()).scroll_offset > 0, "Inspector rail did not respond to wheel scrolling");
    good(rail_scroll.set_scroll_offset(0));
    good(tree->input({.kind=WidgetInputKind::scroll, .x=rail_start.bounds.x+10,
                      .y=rail_start.bounds.y+30, .scroll_y=-40, .precise_scroll=true, .device=PointerDevice::touch}));
    require(take(rail_scroll.snapshot()).scroll_offset > 0, "Inspector rail did not respond to touch scrolling");
    good(rail_scroll.set_scroll_offset(10000));
    (void)take(tree->drawing_snapshot({1999, 350}));
    const auto rail = take(rail_scroll.snapshot());
    const auto last = take(widget(tree, "/option-20").snapshot());
    require(rail.scroll_offset > 0 && last.bounds.y >= rail.bounds.y &&
            last.bounds.y + last.bounds.height <= rail.bounds.y + rail.bounds.height + .1,
            "The final inspector segment cannot be reached in a short window");
    good(tree->input({.kind=WidgetInputKind::pointer_down, .x=last.bounds.x+last.bounds.width/2,
                      .y=last.bounds.y+last.bounds.height/2}));
    good(tree->input({.kind=WidgetInputKind::pointer_up, .x=last.bounds.x+last.bounds.width/2,
                      .y=last.bounds.y+last.bounds.height/2}));
    require(model->option_tab.get() == 20, "The last inspector segment could not be selected by pointer");
    good(host.clear_content());view.reset();tree->close();
}

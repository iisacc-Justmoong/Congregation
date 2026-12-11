#include <Agent/MaskAgent.h>
#include <Application/EditCommand.h>
#include <Canvas/Artwork.h>
#include <Document/LayerLayout.h>
#include <iiFileProvider>
#include <iiJson>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using Value = ii::json::Value;
using Object = Value::Object;

namespace {
// Fail with the violated behavior while preserving the fixture for the caller.
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Return one JSON object member or fail if the protocol response is incomplete.
const Value& member(const Value& value, std::string_view key) {
    auto found = value.find(key);
    if (!found) throw std::runtime_error("Missing response field: " + std::string(key));
    return found->get();
}

// Exercise the same request boundary used by the line-oriented agent process.
Value call(MaskAgentSession& session, std::string method, Object params = {}) {
    return session.invoke(Value(Object{{"method", Value(std::move(method))}, {"params", Value(std::move(params))}}));
}

// Exercise detached planning, atomic publication, history and stale-plan rejection.
void arrangement(const std::filesystem::path& root) {
    using namespace iiSharedCanvas;
    Artwork art(root);
    Document doc; doc.extent = {32, 32};
    doc.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(2, 2, 0xffffffffU)});
    for (const std::string id : {"a", "b", "c", "d", "e"})
        doc.layers.emplace_back(StaticBitmapLayer{{id, id}, StaticSource{"pixels"}});
    doc.relations.groups.insert({"g", "Group", "", LayerGroupMode::PassThrough, true});
    doc.relations.groups.assign("b", "g"); doc.relations.groups.assign("c", "g");
    require(art.replace(std::move(doc)) && art.select("a"), "cannot prepare arrangement fixture");
    const auto initial = art.snapshot();
    const auto revision = art.revision();
    const auto plan = LayerArrangementPlanner{}(art.document(), std::vector<std::string>{"a"},
                                                 LayerArrangement::Forward);
    require(plan.ok() && plan.order == std::vector<std::string>({"b", "c", "a", "d", "e"}),
            "arrangement did not cross a group as one unit");
    require(art.apply_layer_order(plan.order, revision, "a"), "cannot publish layer order: " + art.error());
    require(layerProperties(art.document().layers[2]).id == "a", "layer order was not published");
    const auto moved = art.snapshot();
    require(art.undo() && art.snapshot() == initial && art.redo() && art.snapshot() == moved,
            "arrangement is not one undoable change");
    require(art.select("e"), "cannot select top layer for no-op");
    const auto unchanged = LayerArrangementPlanner{}(art.document(), std::vector<std::string>{"e"},
                                                      LayerArrangement::Front);
    const auto before_noop = art.revision();
    require(unchanged.ok() && art.apply_layer_order(unchanged.order, before_noop, "e") &&
            art.revision() == before_noop && art.snapshot() == moved,
            "no-op arrangement changed the document or revision");
    require(art.select("a"), "cannot restore selected layer");
    const auto stale = LayerArrangementPlanner{}(art.document(), std::vector<std::string>{"a"},
                                                  LayerArrangement::Back);
    require(stale.ok() && art.select("d"), "cannot prepare stale selected layer");
    require(!art.apply_layer_order(stale.order, before_noop, "a") && art.snapshot() == moved,
            "a layer selection change did not reject the stale plan");
    require(art.select("a") && art.visible("d", false), "cannot prepare stale revision");
    const auto before_stale = art.snapshot();
    require(!art.apply_layer_order(stale.order, before_noop, "a") && art.snapshot() == before_stale,
            "stale arrangement changed the document");
    auto locked = art.document(); locked.relations.locks.setLayer("c", LayerLock::Structure);
    require(!LayerArrangementPlanner{}(locked, std::vector<std::string>{"a"},
                                       LayerArrangement::Back).ok(),
            "arrangement crossed a structurally locked group member");
}

// The script owner receives only detached data. A logical group selection
// must survive the isolated session and one atomic publication to its owner.
void scriptGroupSelection(const std::filesystem::path& root) {
    using namespace iiSharedCanvas;
    Document document;document.extent={16,8};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xffffffffU)});
    document.layers.emplace_back(StaticBitmapLayer{{"a","A"},StaticSource{"pixels"}});
    document.layers.emplace_back(StaticBitmapLayer{{"b","B"},StaticSource{"pixels"}});
    layerProperties(document.layers[1]).transform.translationX=6;
    require(document.relations.groups.insert({"g","Group","",LayerGroupMode::PassThrough,true}) &&
            document.relations.groups.assign("a","g"),"cannot prepare script group fixture");
    Artwork owner(root);
    require(owner.replace(std::move(document)) && owner.select_layer_nodes({"g","b"},"g"),
            "cannot select script group rows");
    const auto before=owner.snapshot();const auto revision=owner.revision(),generation=owner.history_generation();
    AgentScriptSelection selection{owner.selected_layers(),owner.selected(),owner.layer_mask_selected(),
        owner.selection_mask_handle(),owner.tiled_selection_handle(),owner.selected_layer_nodes(),owner.active_layer_node()};
    MaskAgentSession isolated(root);
    const auto initialized=isolated.begin_script(before,selection);
    require(bool(initialized),"cannot initialize isolated group script");
    const auto moved=call(isolated,"translate_layers",{{"dx",Value(2.)},{"dy",Value(1.)}});
    require(member(moved,"ok").get<bool>()->get(),"isolated script cannot move selected group rows");
    auto result=isolated.finish_script(owner.history_budget());
    require(bool(result) && result->selection.nodes==selection.nodes && result->selection.active_node=="g",
            "script result lost its logical group selection");
    auto& value=*result;
    require(owner.publish_script_result(std::move(value.document),std::move(value.selection.layers),
        std::move(value.selection.active),value.selection.layer_mask,std::move(value.selection.dense),
        std::move(value.selection.tiled),revision,generation,std::move(value.selection.nodes),
        std::move(value.selection.active_node)),"cannot publish isolated group script");
    require(owner.selected_layer_nodes()==std::vector<std::string>({"g","b"}) && owner.active_layer_node()=="g" &&
        layerProperties(*findLayer(owner.document(),"a")).transform.translationX==2 &&
        layerProperties(*findLayer(owner.document(),"b")).transform.translationX==8,
        "script publication changed the selected rows or lost group movement");
    require(owner.undo() && owner.snapshot()==before,"script group movement did not undo as one edit");
}

// Create a native document with a valid lower layer for clipping.
std::string fixture(const std::filesystem::path& root, const std::filesystem::path& output) {
    Artwork original(root);
    require(original.create(32, 32) && original.add_layer(), "cannot create agent fixture");
    const auto selected = original.selected();
    iiSharedCanvas::BitmapBrush brush;
    brush.argb = 0xff2468acU; brush.size = 6;
    require(original.begin({4, 4}, 1, brush) && original.end({10, 4}, 1),
            "cannot paint agent fixture");
    require(original.save(output), "cannot save agent fixture: " + original.error());
    return selected;
}

// Compare the GUI-facing typed command boundary with the independent native
// JSON session. Both owners start from the same document and retain separate
// history; no window or device is constructed by this contract test.
void editCommandParity(const std::filesystem::path& root) {
    using namespace iiSharedCanvas;
    const auto source=root/"edit-command-source.iisc";
    Artwork seed(root);
    require(seed.create(32,32) && seed.save(source),"cannot prepare edit command document");
    Artwork direct(root);
    require(direct.open(source),"cannot open direct edit document");
    MaskAgentSession agent(root);
    require(member(call(agent,"open",{{"path",Value(path_text(source))}}),"ok").get<bool>()->get(),
            "cannot open agent edit document");
    auto compare=[&] {
        const auto detached=agent.finish_script(64U*1024U*1024U);
        require(bool(detached),"cannot inspect agent document");
        const auto a=renderFrame(direct.document(),0),b=renderFrame(detached->document,0);
        require(a.ok() && b.ok() && a.pixels.pixels==b.pixels.pixels,
                "direct and agent pixels differ");
        require(direct.document().layers.size()==detached->document.layers.size(),
                "direct and agent layer counts differ");
    };
    auto added=execute_edit_command(direct,{.operation=EditOperation::add_layer,.name="Shared edit"});
    auto added_agent=call(agent,"add_layer",{{"name",Value("Shared edit")}});
    require(added.ok && added.changed && member(added_agent,"ok").get<bool>()->get(),"cannot add layer");
    const auto layer=added.layer_id;
    const auto agent_layer=member(member(added_agent,"result"),"layer_id").get<std::string>()->get();
    compare();
    BitmapBrush brush;brush.argb=0xff2468acU;brush.size=6;brush.flow=.8;brush.opacity=.9;
    StrokePoint first;first.position={4,4};first.time=0;first.pressure=.25;
    StrokePoint middle=first;middle.position={12,6};middle.time=.05;middle.pressure=.6;
    StrokePoint last=first;last.position={18,9};last.time=.1;last.pressure=1;
    require(execute_edit_command(direct,{.operation=EditOperation::stroke_begin,.layer_id=layer,.point=first,.brush=brush}).ok &&
            execute_edit_command(direct,{.operation=EditOperation::stroke_extend,.layer_id=layer,.point=middle}).ok,
            "cannot begin direct pressure stroke");
    const auto finished=execute_edit_command(direct,{.operation=EditOperation::stroke_end,.layer_id=layer,.point=last});
    require(finished.ok && finished.committed,"direct stroke did not commit");
    Value::Array samples{
        Value(Object{{"x",Value(4.)},{"y",Value(4.)},{"time",Value(0.)},{"pressure",Value(.25)}}),
        Value(Object{{"x",Value(12.)},{"y",Value(6.)},{"time",Value(.05)},{"pressure",Value(.6)}}),
        Value(Object{{"x",Value(18.)},{"y",Value(9.)},{"time",Value(.1)},{"pressure",Value(1.)}})};
    const auto painted=call(agent,"paint_stroke",{{"layer_id",Value(agent_layer)},
        {"brush",Value(Object{{"size",Value(6.)},{"argb",Value(std::uint64_t(0xff2468acU))},
                                {"flow",Value(.8)},{"opacity",Value(.9)}})},
        {"samples",Value(std::move(samples))}});
    require(member(painted,"ok").get<bool>()->get() &&
            member(member(painted,"result"),"committed").get<bool>()->get(),"agent stroke did not commit");
    compare();
    require(execute_edit_command(direct,{.operation=EditOperation::undo}).ok &&
            member(call(agent,"undo"),"ok").get<bool>()->get(),"stroke undo failed");
    compare();
    require(execute_edit_command(direct,{.operation=EditOperation::redo}).ok &&
            member(call(agent,"redo"),"ok").get<bool>()->get(),"stroke redo failed");
    compare();
    require(execute_edit_command(direct,{.operation=EditOperation::raster_filter,.layer_id=layer,
                                       .filter=ImmediateRasterFilter::blur}).ok &&
            member(call(agent,"raster_filter",{{"operation",Value("blur")},{"layer_id",Value(agent_layer)}}),
                   "ok").get<bool>()->get(),"filter failed");
    compare();
    auto duplicated=execute_edit_command(direct,{.operation=EditOperation::duplicate_layer,.layer_id=layer});
    auto duplicated_agent=call(agent,"duplicate_layer",{{"layer_id",Value(agent_layer)}});
    require(duplicated.ok && member(duplicated_agent,"ok").get<bool>()->get(),"duplicate failed");
    const auto duplicate_id=member(member(duplicated_agent,"result"),"layer_id").get<std::string>()->get();
    compare();
    require(execute_edit_command(direct,{.operation=EditOperation::delete_layer,.layer_id=duplicated.layer_id}).ok &&
            member(call(agent,"delete_layer",{{"layer_id",Value(duplicate_id)}}),"ok").get<bool>()->get(),
            "delete failed");
    compare();
    const auto before=direct.snapshot();
    const auto stale=execute_edit_command(direct,{.operation=EditOperation::add_layer,.name="stale",
                                                  .expected_revision=direct.revision()+1});
    require(!stale.ok && direct.snapshot()==before,"stale direct command changed the document");
    const auto bad=call(agent,"add_layer",{{"name",Value("stale")},{"expected_revision",Value(std::uint64_t(-1))}});
    require(!member(bad,"ok").get<bool>()->get(),"stale agent command was accepted");
    compare();
    const auto direct_png=root/"edit-command-direct.png",agent_png=root/"edit-command-agent.png";
    require(execute_edit_command(direct,{.operation=EditOperation::save_copy,.destination=direct_png,
                                         .format=SaveCopyFormat::png}).ok &&
            member(call(agent,"save_copy",{{"path",Value(path_text(agent_png))},{"format",Value("png")}}),
                   "ok").get<bool>()->get(),"copy export failed");
    require(iiFileProvider::native::File::read(direct_png)==iiFileProvider::native::File::read(agent_png),
            "direct and agent export bytes differ");
    const auto invalid=root/"directory.png";
    std::filesystem::create_directory(invalid);
    const auto revision=direct.revision();
    const auto direct_failure=execute_edit_command(direct,{.operation=EditOperation::save_copy,.destination=invalid,
                                                            .format=SaveCopyFormat::png});
    const auto agent_failure=call(agent,"save_copy",{{"path",Value(path_text(invalid))},{"format",Value("png")}});
    require(!direct_failure.ok && !direct_failure.changed && direct.revision()==revision &&
            !member(agent_failure,"ok").get<bool>()->get() &&
            member(agent_failure,"error").get<std::string>()->get()==direct_failure.error,
            "failed copy did not preserve state or match the shared command error");
    compare();
}
}

int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--serve")
        return serve_mask_agent(std::cin, std::cout, native_path(argv[2])) ? 0 : 1;
    if (argc == 4 && std::string_view(argv[1]) == "--fixture") {
        std::cout << fixture(native_path(argv[2]), native_path(argv[3])) << '\n';
        return 0;
    }
    require(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(), "cannot isolate agent fixture");
    arrangement(directory.path());
    scriptGroupSelection(directory.path());
    editCommandParity(directory.path());
    const auto source = directory.path() / "original.iisc";
    const auto destination = directory.path() / "edited.iisc";
    const auto id = fixture(directory.path(), source);
    const auto original = iiFileProvider::native::File::read(source);
    {
        MaskAgentSession quick(directory.path());
        const auto opened = call(quick, "open", {{"path", Value(path_text(source))}});
        const auto revision = member(member(opened, "result"), "revision").get<std::uint64_t>()->get();
        require(member(call(quick, "select_layer", {{"layer_id", Value(id)}}), "ok").get<bool>()->get(),
                "cannot select quick export layer");
        const auto folder = directory.path() / "quick-export";
        iiFileProvider::native::File::createDirectories(folder);
        const auto exported = call(quick, "quick_export_jpg", {{"directory", Value(path_text(folder))},
                                                                 {"frame", Value(0)}, {"quality", Value(90)}});
        require(member(exported, "ok").get<bool>()->get(), "agent quick export failed");
        const auto& value = member(exported, "result");
        const auto paths = member(value, "paths").get<Value::Array>();
        const auto warnings = member(value, "warnings").get<Value::Array>();
        require(paths && paths->get().size() == 1 && warnings && !warnings->get().empty() &&
                member(value, "revision").get<std::uint64_t>()->get() == revision,
                "agent quick export omitted paths, losses, or preserved revision");
        const auto exported_path = native_path(paths->get()[0].get<std::string>()->get());
        const auto bytes = iiFileProvider::native::File::read(exported_path);
        require(bytes.size() > 2 && static_cast<unsigned char>(bytes[0]) == 0xff &&
                static_cast<unsigned char>(bytes[1]) == 0xd8 && iiFileProvider::native::File::read(source) == original,
                "agent quick export did not produce JPEG or changed its source");
        const auto conflict = call(quick, "quick_export_jpg", {{"directory", Value(path_text(folder))}});
        require(!member(conflict, "ok").get<bool>()->get() &&
                iiFileProvider::native::File::read(exported_path) == bytes,
                "agent quick export replaced an existing file");
        require(!member(call(quick, "quick_export_jpg", {{"directory", Value(path_text(folder))},
                                                          {"quality", Value(101)}}), "ok").get<bool>()->get(),
                "agent quick export accepted an invalid quality");
    }
    {
        MaskAgentSession view_session(directory.path());
        const auto checked = [&](Value response) {
            require(member(response, "ok").get<bool>()->get(), "selection edges agent request failed");
            return response;
        };
        const auto opened_view = checked(call(view_session, "open", {{"path", Value(path_text(source))}}));
        const auto& initial_view = member(opened_view, "result");
        const auto initial_revision = member(initial_view, "revision").get<std::uint64_t>()->get();
        require(!member(initial_view, "view_flipped").get<bool>()->get(), "agent mirror must start disabled");
        const auto mirrored = checked(call(view_session, "set_view_flipped", {{"flipped", Value(true)}}));
        require(member(member(mirrored, "result"), "view_flipped").get<bool>()->get() &&
                member(member(mirrored, "result"), "revision").get<std::uint64_t>()->get() == initial_revision,
                "agent mirror modified the document or did not change its session state");
        require(!member(call(view_session, "set_view_flipped", {{"flipped", Value("true")}}), "ok").get<bool>()->get(),
                "agent accepted a nonboolean view flip setting");
        const auto layers = member(initial_view, "layers").get<Value::Array>();
        std::string other;
        for (const auto& layer : layers->get()) {
            const auto& candidate = member(layer, "id").get<std::string>()->get();
            if (candidate != id) other = candidate;
        }
        require(!other.empty(), "selection edges fixture needs two layers");
        const auto hidden = checked(call(view_session, "set_selection_edges_visible", {{"visible", Value(false)}}));
        require(!member(member(hidden, "result"), "selection_edges_visible").get<bool>()->get(),
                "agent did not hide selection edges");
        const auto layer_only = checked(call(view_session, "select_layer", {{"layer_id", Value(other)}}));
        require(!member(member(layer_only, "result"), "selection_edges_visible").get<bool>()->get(),
                "changing a layer restored selection edges");
        const auto selected = checked(call(view_session, "select_rectangle", {{"x1", Value(1.)}, {"y1", Value(1.)},
                                                                               {"x2", Value(7.)}, {"y2", Value(8.)}}));
        const auto& state = member(selected, "result");
        require(member(state, "selection_edges_visible").get<bool>()->get() &&
                member(state, "has_selection").get<bool>()->get() &&
                member(state, "revision").get<std::uint64_t>()->get() == initial_revision &&
                iiFileProvider::native::File::read(source) == original,
                "new pixel selection failed to restore agent edges or changed the source document");
        checked(call(view_session, "set_selection_edges_visible", {{"visible", Value(false)}}));
        const auto reselected = checked(call(view_session, "select_rectangle", {{"x1", Value(1.)}, {"y1", Value(1.)},
                                                                                 {"x2", Value(7.)}, {"y2", Value(8.)}}));
        require(member(member(reselected, "result"), "selection_edges_visible").get<bool>()->get() &&
                member(member(reselected, "result"), "revision").get<std::uint64_t>()->get() == initial_revision,
                "selecting an identical pixel region did not restore agent edges");
        const auto invalid = call(view_session, "set_selection_edges_visible", {{"visible", Value("invalid")}});
        require(!member(invalid, "ok").get<bool>()->get(), "agent accepted a nonboolean edge setting");
    }
    {
        MaskAgentSession aspect(directory.path());
        const auto opened = call(aspect, "open", {{"path", Value(path_text(source))}});
        const auto& initial = member(opened, "result");
        const auto revision = member(initial, "revision").get<std::uint64_t>()->get();
        require(member(initial, "pixel_aspect_correction").get<bool>()->get() &&
                member(initial, "pixel_aspect_numerator").get<std::uint64_t>()->get() == 1,
                "agent aspect defaults do not reflect the document and independent view");
        const auto toggled = call(aspect, "set_pixel_aspect_correction", {{"enabled", Value(false)}});
        require(member(toggled, "ok").get<bool>()->get() &&
                !member(member(toggled, "result"), "pixel_aspect_correction").get<bool>()->get() &&
                member(member(toggled, "result"), "revision").get<std::uint64_t>()->get() == revision,
                "agent aspect correction edited its document");
        const auto edited = call(aspect, "set_pixel_aspect_ratio", {{"numerator", Value(768)}, {"denominator", Value(702)}});
        require(member(edited, "ok").get<bool>()->get() &&
                member(member(edited, "result"), "pixel_aspect_numerator").get<std::uint64_t>()->get() == 768,
                "agent aspect metadata edit failed");
        const auto undone = call(aspect, "undo");
        require(member(member(undone, "result"), "pixel_aspect_numerator").get<std::uint64_t>()->get() == 1,
                "agent aspect edit cannot be undone");
        require(!member(call(aspect, "set_pixel_aspect_ratio", {{"numerator", Value(0)}, {"denominator", Value(1)}}), "ok").get<bool>()->get() &&
                !member(call(aspect, "set_pixel_aspect_ratio", {{"numerator", Value(1.5)}, {"denominator", Value(1)}}), "ok").get<bool>()->get() &&
                !member(call(aspect, "set_pixel_aspect_correction", {{"enabled", Value("true")}}), "ok").get<bool>()->get(),
                "agent accepted invalid aspect arguments");
    }
    {
        MaskAgentSession copy(directory.path());
        require(member(call(copy, "open", {{"path", Value(path_text(source))}}), "ok").get<bool>()->get(),
                "cannot open copy agent fixture");
        const auto changed = call(copy, "set_pixel_aspect_ratio", {{"numerator", Value(10)}, {"denominator", Value(11)}});
        require(member(changed, "ok").get<bool>()->get(), "cannot modify copy agent fixture");
        const auto revision = member(member(changed, "result"), "revision").get<std::uint64_t>()->get();
        const auto copied = call(copy, "save_copy", {{"path", Value(path_text(directory.path() / "copy.iisc"))}});
        require(member(copied, "ok").get<bool>()->get() &&
                member(member(copied, "result"), "revision").get<std::uint64_t>()->get() == revision &&
                iiFileProvider::native::File::read(source) == original,
                "agent copy changed the source or document revision");
        const auto png_path=directory.path()/"agent-copy.png";
        const auto png=call(copy,"save_copy",{{"path",Value(path_text(png_path))},{"format",Value("png")}});
        require(member(png,"ok").get<bool>()->get() &&
                iiFileProvider::native::File::read(png_path).starts_with("\x89PNG\r\n\x1a\n") &&
                member(member(png,"result"),"revision").get<std::uint64_t>()->get()==revision &&
                member(member(png,"result"),"warnings").get<Value::Array>() &&
                !member(call(copy,"save_copy",{{"path",Value(path_text(directory.path()/"bad.png"))},
                                                {"format",Value("invalid")}}),"ok").get<bool>()->get(),
                "agent copy format failed or accepted an invalid format");
        require(!member(call(copy, "save_copy", {{"path", Value(path_text(source))}}), "ok").get<bool>()->get() &&
                iiFileProvider::native::File::read(source) == original,
                "agent copy overwrote its open source");
    }
    {
        MaskAgentSession layout(directory.path());
        const auto opened = call(layout, "open", {{"path", Value(path_text(source))}});
        require(member(opened, "ok").get<bool>()->get(), "cannot open alignment agent fixture");
        const auto revision = member(member(opened, "result"), "revision").get<std::uint64_t>()->get();
        require(member(call(layout, "select_layer", {{"layer_id", Value(id)}}), "ok").get<bool>()->get() &&
                member(call(layout, "select_rectangle", {{"x1", Value(0.)}, {"y1", Value(0.)},
                    {"x2", Value(20.)}, {"y2", Value(20.)}}), "ok").get<bool>()->get(),
                "cannot prepare alignment selection");
        const auto aligned = call(layout, "layout_layers", {{"operation", Value("align_right")}, {"frame", Value(0)}});
        require(member(aligned, "ok").get<bool>()->get() &&
                member(member(aligned, "result"), "revision").get<std::uint64_t>()->get() != revision &&
                member(call(layout, "undo"), "ok").get<bool>()->get(),
                "agent alignment failed to publish an undoable edit");
        require(!member(call(layout, "layout_layers", {{"operation", Value("unknown")}}), "ok").get<bool>()->get() &&
                !member(call(layout, "layout_layers", {{"operation", Value("align_left")}, {"frame", Value(1.5)}}),
                        "ok").get<bool>()->get(),
                "agent accepted an invalid layout operation or frame");
    }
    {
        MaskAgentSession links(directory.path());
        const auto opened = call(links,"open",{{"path",Value(path_text(source))}});
        const auto& initial = member(opened,"result");
        const auto all = member(initial,"layers").get<Value::Array>();
        require(all && all->get().size()==2,"link fixture requires two layers");
        const auto first=member(all->get()[0],"id").get<std::string>()->get();
        const auto second=member(all->get()[1],"id").get<std::string>()->get();
        const auto selected=call(links,"select_layers",{{"layer_ids",Value(Value::Array{Value(first),Value(second)})},
                                                          {"active",Value(first)}});
        require(member(selected,"ok").get<bool>()->get(),"agent cannot select explicit layers");
        const auto linked=call(links,"link_layers",{{"linked",Value(true)}});
        require(member(linked,"ok").get<bool>()->get(),"agent cannot link selected layers");
        const auto revision=member(member(linked,"result"),"revision").get<std::uint64_t>()->get();
        require(member(call(links,"select_layer",{{"layer_id",Value(first)}}),"ok").get<bool>()->get(),
                "agent cannot choose linked anchor");
        const auto expanded=call(links,"select_linked_layers");
        require(member(expanded,"ok").get<bool>()->get() &&
                member(member(expanded,"result"),"selected_layer_ids").get<Value::Array>()->get().size()==2 &&
                member(member(expanded,"result"),"revision").get<std::uint64_t>()->get()==revision,
                "agent linked selection changed history or missed a layer");
        require(!member(call(links,"select_layers",{{"layer_ids",Value(Value::Array{Value(first),Value(first)})},
                                                     {"active",Value(first)}}),"ok").get<bool>()->get(),
                "agent accepted duplicate selection identities");
    }
    {
        MaskAgentSession groups(directory.path());
        const auto opened=call(groups,"open",{{"path",Value(path_text(source))}});
        const auto rows=member(member(opened,"result"),"layers").get<Value::Array>();
        require(rows && rows->get().size()==2,"group fixture requires two layers");
        const auto first=member(rows->get()[0],"id").get<std::string>()->get();
        const auto second=member(rows->get()[1],"id").get<std::string>()->get();
        require(member(call(groups,"select_layers",{{"layer_ids",Value(Value::Array{Value(first),Value(second)})},
                {"active",Value(first)}}),"ok").get<bool>()->get(),"group fixture selection failed");
        const auto grouped=call(groups,"group_layers",{{"group_id",Value("agent-group")},{"name",Value("Agent Group")}});
        require(member(grouped,"ok").get<bool>()->get(),"agent could not group selected layers");
        const auto group_rows=member(member(grouped,"result"),"groups").get<Value::Array>();
        require(group_rows && group_rows->get().size()==1 &&
                member(group_rows->get().front(),"id").get<std::string>()->get()=="agent-group",
                "agent did not expose the created group");
        const auto hidden=call(groups,"set_group_visible",{{"group_id",Value("agent-group")},{"visible",Value(false)}});
        require(member(hidden,"ok").get<bool>()->get() &&
                !member(member(member(hidden,"result"),"groups").get<Value::Array>()->get().front(),"visible").get<bool>()->get() &&
                member(call(groups,"undo"),"ok").get<bool>()->get(), "agent group visibility was not reversible");
        require(member(call(groups,"ungroup_layers",{{"group_id",Value("agent-group")}}),"ok").get<bool>()->get() &&
                member(call(groups,"undo"),"ok").get<bool>()->get(),"agent could not undo ungrouping");
    }
    {
        MaskAgentSession edits(directory.path());
        const auto succeeded = [&](Value value) {
            const auto ok = member(value, "ok").get<bool>();
            require(ok && ok->get(), "pixel agent request failed");
            return value;
        };
        const auto open_state = succeeded(call(edits, "open", {{"path", Value(path_text(source))}}));
        const auto original_layers = member(member(open_state, "result"), "layers").get<Value::Array>();
        const auto original_layer = std::ranges::find_if(original_layers->get(), [&](const Value& layer) {
            return member(layer, "id").get<std::string>()->get()==id;
        });
        require(original_layer!=original_layers->get().end(), "original selected layer missing");
        const auto original_name=member(*original_layer, "name").get<std::string>()->get();
        const auto bottom = std::ranges::find_if(original_layers->get(), [&](const Value& layer) {
            return member(layer, "id").get<std::string>()->get() != id;
        });
        require(bottom != original_layers->get().end(), "automatic adjustment fixture has no lower layer");
        succeeded(call(edits, "select_layer", {{"layer_id", member(*bottom, "id")}}));
        for (const auto* operation : {"tone", "contrast", "color"})
            succeeded(call(edits, "auto_adjust", {{"operation", Value(operation)}, {"frame", Value(0)}}));
        require(!member(call(edits, "auto_adjust", {{"operation", Value("invalid")}}), "ok").get<bool>()->get(),
                "agent accepted an unknown automatic adjustment");
        for (const auto* operation : {"sharpen", "more", "edges"})
            succeeded(call(edits, "sharpen", {{"operation", Value(operation)}, {"frame", Value(0)}}));
        require(!member(call(edits, "sharpen", {{"operation", Value("invalid")}}), "ok").get<bool>()->get(),
                "agent accepted an unknown sharpening filter");
        for (const auto* operation : {"average", "blur", "blur_more", "despeckle", "facet", "fragment", "find_edges", "solarize", "ntsc_colors"})
            succeeded(call(edits, "raster_filter", {{"operation", Value(operation)}, {"frame", Value(0)}}));
        require(!member(call(edits, "raster_filter", {{"operation", Value("invalid")}}), "ok").get<bool>()->get(),
                "agent accepted an unknown immediate raster filter");
        const auto cloud_parameters = [](const char* operation) {
            return Object{{"operation", Value(operation)}, {"foreground", Value(std::uint64_t{0xff1280e0U})},
                          {"background", Value(std::uint64_t{0xffe0b020U})}, {"seed", Value(std::uint64_t{42})},
                          {"frame", Value(0)}};
        };
        for (const auto* operation : {"clouds", "difference_clouds"})
            succeeded(call(edits, "render_clouds", cloud_parameters(operation)));
        const auto before_invalid_cloud = succeeded(call(edits, "state"));
        const auto revision_before_invalid_cloud = member(member(before_invalid_cloud, "result"), "revision").get<std::uint64_t>()->get();
        auto negative_seed = cloud_parameters("clouds"); negative_seed["seed"] = Value(-1);
        auto oversized_color = cloud_parameters("clouds"); oversized_color["foreground"] = Value(std::uint64_t{1} << 32);
        require(!member(call(edits, "render_clouds", cloud_parameters("invalid")), "ok").get<bool>()->get() &&
                !member(call(edits, "render_clouds", {{"operation", Value("clouds")}}), "ok").get<bool>()->get() &&
                !member(call(edits, "render_clouds", std::move(negative_seed)), "ok").get<bool>()->get() &&
                !member(call(edits, "render_clouds", std::move(oversized_color)), "ok").get<bool>()->get() &&
                member(member(succeeded(call(edits, "state")), "result"), "revision").get<std::uint64_t>()->get() == revision_before_invalid_cloud,
                "invalid cloud input changed the agent document");
        succeeded(call(edits, "select_layer", {{"layer_id", Value(id)}}));
        const auto revealed = succeeded(call(edits, "reveal_all"));
        require(member(member(revealed, "result"), "canvas_width").get<std::uint64_t>()->get() == 32,
                "agent reveal all did not return the canvas state");
        const auto before_move = succeeded(call(edits, "select_all_layers"));
        const auto moved_all = succeeded(call(edits, "translate_layers", {{"dx", Value(2.0)}, {"dy", Value(-1.0)}}));
        require(member(member(moved_all, "result"), "selected_layer_ids").get<Value::Array>()->get().size() == 2 &&
                member(member(moved_all, "result"), "revision").get<std::uint64_t>()->get() !=
                    member(member(before_move, "result"), "revision").get<std::uint64_t>()->get(),
                "agent failed to move its complete layer selection");
        succeeded(call(edits, "undo"));
        const auto transformed = succeeded(call(edits, "transform_layers", {{"operation", Value("flip_horizontal")}}));
        require(member(member(transformed, "result"), "selected_layer_ids").get<Value::Array>()->get().size() == 2,
                "agent did not transform the complete selection");
        require(!member(call(edits, "transform_layers", {{"operation", Value("invalid")}}), "ok").get<bool>()->get(),
                "agent accepted an unknown layer transform");
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "select_layer", {{"layer_id", Value(id)}}));
        const auto before_isolation = succeeded(call(edits, "state"));
        const auto isolated = succeeded(call(edits, "set_layer_isolation", {{"enabled", Value(true)}}));
        const auto& isolated_state = member(isolated, "result");
        const auto isolated_layers = member(isolated_state, "visible_layers").get<Value::Array>();
        require(member(isolated_state, "layer_isolation").get<bool>()->get() && isolated_layers &&
                isolated_layers->get().size() == 1 &&
                isolated_layers->get().front().get<std::string>()->get() == id &&
                member(isolated_state, "revision").get<std::uint64_t>()->get() ==
                    member(member(before_isolation, "result"), "revision").get<std::uint64_t>()->get(),
                "agent isolation did not filter the selected layer without a document edit");
        const auto selected_bottom = succeeded(call(edits, "select_layer", {{"layer_id", member(*bottom, "id")}}));
        const auto bottom_visible = member(member(selected_bottom, "result"), "visible_layers").get<Value::Array>();
        require(bottom_visible && bottom_visible->get().size() == 1 &&
                bottom_visible->get().front().get<std::string>()->get() == member(*bottom, "id").get<std::string>()->get(),
                "agent isolation did not follow a new layer selection");
        const auto selected_all = succeeded(call(edits, "select_all_layers"));
        const auto& all_state = member(selected_all, "result");
        require(member(all_state, "selected_layer_ids").get<Value::Array>()->get().size() == 2 &&
                member(all_state, "visible_layers").get<Value::Array>()->get().size() == 2 &&
                member(all_state, "layer_id").get<std::string>()->get() == member(*bottom, "id").get<std::string>()->get() &&
                member(all_state, "revision").get<std::uint64_t>()->get() ==
                    member(member(before_isolation, "result"), "revision").get<std::uint64_t>()->get(),
                "agent All Layers changed content or failed to expose both selected rows");
        const auto deselected = succeeded(call(edits, "deselect_layers"));
        const auto& deselected_state = member(deselected, "result");
        require(member(deselected_state, "layer_id").get<std::string>()->get().empty() &&
                member(deselected_state, "layer_isolation").get<bool>()->get() &&
                member(deselected_state, "visible_layers").get<Value::Array>()->get().empty() &&
                member(deselected_state, "revision").get<std::uint64_t>()->get() ==
                    member(member(before_isolation, "result"), "revision").get<std::uint64_t>()->get(),
                "agent deselection changed the document or retained an isolated row");
        succeeded(call(edits, "select_layer", {{"layer_id", Value(id)}}));
        succeeded(call(edits, "set_layer_isolation", {{"enabled", Value(false)}}));
#if CONGREGATION_LAYER_NAME_FILTER
        const auto searched = succeeded(call(edits, "find_layers", {{"query", Value("unmatched-layer-query")}}));
        const auto& search_state = member(searched, "result");
        const auto search_rows = member(search_state, "visible_layers").get<Value::Array>();
        require(member(search_state, "layer_name_search_active").get<bool>()->get() && search_rows &&
                search_rows->get().empty() && member(search_state, "layer_id").get<std::string>()->get() == id &&
                member(search_state, "revision").get<std::uint64_t>()->get() ==
                    member(member(before_isolation, "result"), "revision").get<std::uint64_t>()->get(),
                "agent layer search changed document selection or revision");
        const auto all_names = succeeded(call(edits, "find_layers", {{"query", Value("")}}));
        require(member(member(all_names, "result"), "visible_layers").get<Value::Array>()->get().size() == 2,
                "empty agent search did not restore all layers");
        const auto cleared = succeeded(call(edits, "clear_layer_filter"));
        require(!member(member(cleared, "result"), "layer_name_search_active").get<bool>()->get(),
                "agent filter did not clear");
#endif
        const auto vector_created = succeeded(call(edits, "create_vector_mask",
            {{"mode", Value("hide_all")}, {"asset_id", Value("agent-vector-mask")}}));
        require(member(member(vector_created, "result"), "has_vector_mask").get<bool>()->get() &&
                member(member(vector_created, "result"), "vector_mask_enabled").get<bool>()->get(),
                "agent did not publish the vector mask state");
        const auto vector_disabled = succeeded(call(edits, "set_vector_mask_enabled", {{"enabled", Value(false)}}));
        require(!member(member(vector_disabled, "result"), "vector_mask_enabled").get<bool>()->get(),
                "agent did not disable the vector mask");
        const auto vector_removed = succeeded(call(edits, "remove_vector_mask"));
        require(!member(member(vector_removed, "result"), "has_vector_mask").get<bool>()->get(),
                "agent did not remove the vector mask");
        const auto css = succeeded(call(edits, "layer_css", {{"frame", Value(0)}}));
        const auto& css_result = member(css, "result");
        require(member(css_result, "declarations").get<std::string>()->get().find("width:") != std::string::npos &&
                !member(css_result, "losses").get<Value::Array>()->get().empty(),
                "agent did not return CSS and raster content loss");
        require(!member(call(edits, "layer_css", {{"frame", Value(-1)}}), "ok").get<bool>()->get(),
                "agent accepted an invalid CSS frame");
        const auto svg = succeeded(call(edits, "layer_svg", {{"frame", Value(0)}}));
        const auto& svg_result = member(svg, "result");
        require(member(svg_result, "svg").get<std::string>()->get().find("<svg") != std::string::npos &&
                member(svg_result, "rasterized").get<bool>()->get(),
                "agent did not return SVG and rasterization status");
        const auto renamed = succeeded(call(edits, "rename_layer", {{"layer_id", Value(id)}, {"name", Value("Agent name")}}));
        const auto renamed_layers = member(member(renamed, "result"), "layers").get<Value::Array>();
        require(renamed_layers && std::ranges::any_of(renamed_layers->get(), [&](const Value& layer) {
            return member(layer, "id").get<std::string>()->get()==id &&
                   member(layer, "name").get<std::string>()->get()=="Agent name";
        }), "agent did not rename the requested layer");
        const auto reverted = succeeded(call(edits, "revert"));
        const auto reverted_layers = member(member(reverted, "result"), "layers").get<Value::Array>();
        require(reverted_layers && std::ranges::any_of(reverted_layers->get(), [&](const Value& layer) {
            return member(layer, "id").get<std::string>()->get()==id &&
                   member(layer, "name").get<std::string>()->get()==original_name;
        }), "revert did not restore the saved layer name");
        const auto undo_revert = succeeded(call(edits, "undo"));
        const auto undo_layers = member(member(undo_revert, "result"), "layers").get<Value::Array>();
        require(undo_layers && std::ranges::any_of(undo_layers->get(), [&](const Value& layer) {
            return member(layer, "id").get<std::string>()->get()==id &&
                   member(layer, "name").get<std::string>()->get()=="Agent name";
        }), "revert was not undoable");
        succeeded(call(edits, "undo"));
        const auto flattened = succeeded(call(edits, "flatten_image"));
        const auto flattened_layers = member(member(flattened, "result"), "layers").get<Value::Array>();
        require(flattened_layers && flattened_layers->get().size() == 1,
                "agent did not flatten the document");
        succeeded(call(edits, "undo"));
        const auto merged = succeeded(call(edits, "merge_down"));
        const auto merged_layers = member(member(merged, "result"), "layers").get<Value::Array>();
        require(merged_layers && merged_layers->get().size() == 1, "agent did not merge the selected layer");
        succeeded(call(edits, "undo"));
        const auto visible_merge = succeeded(call(edits, "merge_visible"));
        const auto visible_layers = member(member(visible_merge, "result"), "layers").get<Value::Array>();
        require(visible_layers && visible_layers->get().size() == 1, "agent did not merge visible layers");
        succeeded(call(edits, "undo"));
        const auto invalid_name = call(edits, "rename_layer", {{"layer_id", Value(id)}, {"name", Value("")}});
        require(!member(invalid_name, "ok").get<bool>()->get(), "agent accepted an empty layer name");
        const auto backward = succeeded(call(edits, "arrange_layer", {{"direction", Value("backward")}}));
        const auto order = member(member(backward, "result"), "layers").get<Value::Array>();
        require(order && member(order->get().front(), "id").get<std::string>()->get() == id,
                "agent did not move the layer backward");
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "create_layer_mask", {{"frame", Value(0)}, {"mode", Value("hide_all")}}));
        succeeded(call(edits, "apply_layer_mask"));
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "set_layer_mask_enabled", {{"enabled", Value(false)}}));
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "create_mask_from_transparency"));
        succeeded(call(edits, "undo"));
        const auto invalid_direction = call(edits, "arrange_layer", {{"direction", Value("sideways")}});
        require(!member(invalid_direction, "ok").get<bool>()->get(), "agent accepted an unknown arrangement");
        succeeded(call(edits, "select_rectangle", {{"x1", Value(2.)}, {"y1", Value(1.)},
                                                     {"x2", Value(13.)}, {"y2", Value(8.)}}));
        const auto feathered=succeeded(call(edits,"feather_selection",{{"radius",Value(2.)}}));
        require(member(member(feathered,"result"),"has_selection").get<bool>()->get(),
                "agent did not retain the feathered selection");
        succeeded(call(edits,"undo"));
        require(!member(call(edits,"feather_selection",{{"radius",Value(true)}}),"ok").get<bool>()->get(),
                "agent accepted a boolean feather radius");
        succeeded(call(edits,"resize_selection",{{"operation",Value("expand")},{"radius",Value(2)}}));
        succeeded(call(edits,"undo"));
        succeeded(call(edits,"resize_selection",{{"operation",Value("contract")},{"radius",Value(1)}}));
        succeeded(call(edits,"undo"));
        require(!member(call(edits,"resize_selection",{{"operation",Value("contract")},{"radius",Value(1.5)}}),"ok").get<bool>()->get() &&
                !member(call(edits,"resize_selection",{{"operation",Value("other")},{"radius",Value(1)}}),"ok").get<bool>()->get(),
                "agent accepted an invalid selection resize");
        succeeded(call(edits,"border_selection",{{"width",Value(2)}}));
        succeeded(call(edits,"undo"));
        succeeded(call(edits,"smooth_selection",{{"radius",Value(1)}}));
        succeeded(call(edits,"undo"));
        require(!member(call(edits,"border_selection",{{"width",Value(201)}}),"ok").get<bool>()->get() &&
                !member(call(edits,"border_selection",{{"width",Value(1.5)}}),"ok").get<bool>()->get() &&
                !member(call(edits,"smooth_selection",{{"radius",Value(101)}}),"ok").get<bool>()->get() &&
                !member(call(edits,"smooth_selection",{{"radius",Value(true)}}),"ok").get<bool>()->get(),
                "agent accepted an invalid selection refinement");
        succeeded(call(edits, "grow_selection", {{"frame", Value(0)}, {"tolerance", Value(0.)},
                                                   {"current_layer", Value(true)}, {"antialias", Value(false)}}));
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "similar_selection", {{"frame", Value(0)}, {"tolerance", Value(0.)},
                                                      {"current_layer", Value(true)}, {"antialias", Value(false)}}));
        succeeded(call(edits, "undo"));
        const auto crop = succeeded(call(edits, "crop_to_selection"));
        const auto& cropped = member(crop, "result");
        require(member(cropped, "canvas_width").get<std::uint64_t>()->get() == 11 &&
                member(cropped, "canvas_height").get<std::uint64_t>()->get() == 7,
                "agent did not crop to the selected rectangle");
        succeeded(call(edits, "undo"));
        const auto rotated = succeeded(call(edits, "orient_canvas", {{"operation", Value("rotate_clockwise")}}));
        require(member(member(rotated, "result"), "canvas_width").get<std::uint64_t>()->get() == 32,
                "agent could not rotate the canvas");
        succeeded(call(edits, "undo"));
        const auto arbitrary = succeeded(call(edits, "rotate_canvas", {{"degrees", Value(30.)}}));
        require(member(member(arbitrary, "result"), "canvas_width").get<std::uint64_t>()->get() == 44,
                "agent could not rotate to an arbitrary angle");
        succeeded(call(edits, "undo"));
        const auto bad_rotation = call(edits, "rotate_canvas", {{"degrees", Value(true)}});
        require(!member(bad_rotation, "ok").get<bool>()->get(), "agent accepted a boolean angle");
        const auto invalid_orientation = call(edits, "orient_canvas", {{"operation", Value("arbitrary")}});
        require(!member(invalid_orientation, "ok").get<bool>()->get(), "agent accepted an unknown orientation");
        const auto invalid_tolerance = call(edits, "grow_selection", {{"tolerance", Value(-1.)}});
        require(!member(invalid_tolerance, "ok").get<bool>()->get(), "agent accepted invalid color tolerance");
        const auto cut = succeeded(call(edits, "cut_pixels", {{"frame", Value(0)}}));
        const auto& payload = member(cut, "result");
        const auto png = member(payload, "clipboard_png").get<Value::Array>();
        require(png && png->get().size() > 8, "agent cut did not return PNG bytes");
        const auto first = png->get()[0].get<std::uint64_t>();
        require(first && first->get() == 0x89U, "agent cut returned an invalid PNG signature");
        succeeded(call(edits, "undo"));
        succeeded(call(edits, "clear_pixels", {{"frame", Value(0)}}));
        succeeded(call(edits, "undo"));
        const auto invalid_frame = call(edits, "cut_pixels", {{"frame", Value(-1)}});
        require(!member(invalid_frame, "ok").get<bool>()->get(), "agent accepted a negative frame");
        const auto before_purge = succeeded(call(edits, "state"));
        const auto purged = succeeded(call(edits, "purge_histories"));
        const auto& before_purge_state = member(before_purge, "result");
        const auto& purged_state = member(purged, "result");
        require(!member(purged_state, "can_undo").get<bool>()->get() &&
                !member(purged_state, "can_redo").get<bool>()->get() &&
                member(purged_state, "revision").get<std::uint64_t>()->get() ==
                    member(before_purge_state, "revision").get<std::uint64_t>()->get() &&
                member(purged_state, "has_selection").get<bool>()->get() ==
                    member(before_purge_state, "has_selection").get<bool>()->get(),
                "agent purge changed document state or retained histories");
        require(iiFileProvider::native::File::read(source) == original,
                "pixel agent changed the original without an explicit save");
    }
    MaskAgentSession session(directory.path());
    const auto success = [&](Value value) {
        const auto state = member(value, "ok").get<bool>();
        require(state && state->get(), "agent request failed");
        return value;
    };
    const auto opened = success(call(session, "open", {{"path", Value(path_text(source))}}));
    const auto layers = member(member(opened, "result"), "layers").get<Value::Array>();
    require(layers && std::ranges::any_of(layers->get(), [&](const Value& value) {
                const auto name = member(value, "id").get<std::string>();
                return name && name->get() == id;
            }), "agent could not discover the document's layer identities");
    success(call(session, "select_layer", {{"layer_id", Value(id)}}));
    success(call(session, "create_layer_mask", {{"frame", Value(0)}}));
    success(call(session, "paint_layer_mask", {{"x1", Value(4.)}, {"y1", Value(4.)},
        {"x2", Value(10.)}, {"y2", Value(4.)}, {"size", Value(6.)}, {"argb", Value(std::uint64_t(0xff000000U))}}));
    success(call(session, "undo")); success(call(session, "redo"));
    success(call(session, "set_clipping_mask", {{"enabled", Value(true)}}));
    const auto state = success(call(session, "state"));
    const auto& result = member(state, "result");
    require(member(result, "has_mask").get<bool>()->get() && member(result, "clipped").get<bool>()->get(),
            "agent state did not expose the mask and clipping");
    require(iiFileProvider::native::File::read(source) == original, "agent modified the source without saving");
    const auto unsaved_open = call(session, "open", {{"path", Value(path_text(source))}});
#if CONGREGATION_DESKTOP_DOCUMENTS
    require(member(unsaved_open, "ok").get<bool>()->get() &&
            member(member(unsaved_open, "result"), "has_mask").get<bool>()->get() &&
            member(member(unsaved_open, "result"), "clipped").get<bool>()->get(),
            "reopening the same file lost the current agent edits");
#else
    require(!member(unsaved_open, "ok").get<bool>()->get(), "opening another file discarded unsaved agent edits");
#endif
    iiFileProvider::native::File::write(source, "external edit");
    const auto conflict = call(session, "save", {{"path", Value(path_text(source))}});
    require(!member(conflict, "ok").get<bool>()->get() &&
            iiFileProvider::native::File::read(source) == "external edit",
            "agent overwrote a changed source file");
    success(call(session, "save", {{"path", Value(path_text(destination))}}));
    Artwork reopened(directory.path());
    require(reopened.open(destination), "cannot reopen agent output");
    const auto* item = iiSharedCanvas::findLayer(reopened.document(), id);
    require(item && iiSharedCanvas::layerProperties(*item).appearance.rasterMask &&
            iiSharedCanvas::layerProperties(*item).appearance.clippedToBelow,
            "agent changes did not survive explicit save");
    const auto invalid = call(session, "unknown");
    require(!member(invalid, "ok").get<bool>()->get(), "unknown method was accepted");
    std::cout << "mask agent passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

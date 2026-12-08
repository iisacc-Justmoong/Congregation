#include <Application/AppMenu.h>
#include <Canvas/SmartGuides.h>
#include <iiSharedCanvas>
#if CONGREGATION_EXTRAS_VIEW_TEST
#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Shared/Style.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void require(bool value,const char *message) {if (!value) throw std::runtime_error(message);}
ii::gui::AppMenuItem *find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto &item:items) {if (item.id==id) return &item;if (auto *child=find(item.children,id)) return child;}
    return nullptr;
}
void menu_contract() {
    for (auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                              ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> received;auto menu=application_menu([&](Action action){received.push_back(action);},host);
        for (auto [id,action]:std::array{std::pair{"view-show-artboard-names",Action::toggle_artboard_names},
                                        std::pair{"view-show-smart-guides",Action::toggle_smart_guides},
                                        std::pair{"view-show-count",Action::toggle_count}}) {
            auto *item=find(menu,id);require(item && item->enabled && item->checked && item->triggered,"Missing desktop extra command");
            item->triggered();require(received.back()==action,"Extra callback reached the wrong action");
            require(set_menu_checked(menu,id,false) && !item->checked,"Extra checked state failed");
        }
    }
}
void guide_contract() {
    const std::array x{10.,20.};
    const std::array targets_x{10.25,9.75,50.};
    const std::array y{3.},targets_y{4.};
    auto found=resolve_smart_guides({{x,targets_x,2.},{y,targets_y,1.},1.,7});
    require(found && found->vertical==10.25 && found->horizontal==4.,"Nearest guide or equal-distance ordering failed");
    require(!resolve_smart_guides({{x,targets_x,2.},{y,targets_y,1.},1.,6}),"Comparison limit ignored");
    require(!resolve_smart_guides({{x,targets_x,0.},{y,targets_y,1.},1.,7}),"Invalid scale accepted");
    const std::array bad{std::numeric_limits<double>::infinity()};
    require(!resolve_smart_guides({{bad,targets_x,1.},{y,targets_y,1.},1.,7}),"Nonfinite guide accepted");
    found=resolve_smart_guides({{x,targets_x,2.},{y,targets_y,1.},0.,7});
    require(found && !found->vertical && !found->horizontal,"Nonaligned guide appeared");
}
#if CONGREGATION_EXTRAS_VIEW_TEST
template<class T>T take(ii::core::Result<T> value) {if (!value) throw std::runtime_error(value.error().message);return std::move(*value);}
void view_contract(const std::filesystem::path &root) {
    using namespace iiSharedCanvas;
    Document doc;doc.extent={100,80};doc.timeline.frameCount=1;
    doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(100,80,0xff112233U)});
    doc.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"pixels"}});
    doc.artboards.push_back({"board","Example board",{{10,10},{30,30}},0,true});
    doc.countGroups.push_back({"g1","Cells",0xff336699U,4,12,true,{{"m1",20,20}}});
    Artwork art(root);require(art.replace(std::move(doc)),"Cannot create extras fixture");
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"extras-host",{160,160}));ii::gui::Widget surface;
    auto content=host.set_content([&](ii::gui::WidgetBuilder &builder)->ii::core::Result<void>{
        auto item=builder.absolute_stack({},"extras-canvas",{160,160});if(!item)return std::unexpected(item.error());
        surface=*item;return {};
    });
    require(content.has_value(),"Cannot create headless extras surface");
    (void)take(tree->drawing_snapshot({160,160}));
    CanvasView canvas(art);canvas.rulers=false;canvas.attach(surface);
    art.document_prepared=[&](const auto& change,const auto& before,const auto& after){canvas.prepare_change(change,before,after);};
    art.document_changed=[&](const auto& change){canvas.refresh_change(change);};
    const auto contains_text=[&](std::string_view text) {
        const auto frame=take(tree->drawing_snapshot({160,160}));bool found=false;
        const auto check=[&](const auto &items){for(const auto &item:items) if(item.text==text) found=true;};
        check(frame.texts);for(const auto &overlay:frame.overlays)check(overlay.texts);return found;
    };
    const auto image_count=[&](std::array<std::uint8_t,4> rgba) {
        const auto frame=take(tree->drawing_snapshot({160,160}));std::size_t count=0;
        const auto check=[&](const auto &items){for(const auto &item:items)
            if(item.image && item.image->width()==1 && item.image->height()==1 && std::ranges::equal(item.image->rgba(),rgba)) ++count;};
        check(frame.images);for(const auto &overlay:frame.overlays)check(overlay.images);return count;
    };
    require(contains_text("Example board") && contains_text("1") && image_count({0x33,0x66,0x99,0xff})==1,
            "Artboard name or count marker missing");
    canvas.artboard_names_visible=false;canvas.count_visible=false;canvas.render();
    require(!contains_text("Example board") && !contains_text("1") && image_count({0x33,0x66,0x99,0xff})==0,
            "Extra visibility did not hide overlays");
    canvas.artboard_names_visible=true;canvas.count_visible=true;canvas.extras=false;canvas.render();
    require(!contains_text("Example board") && image_count({0x33,0x66,0x99,0xff})==0,"Extras master did not hide overlays");
    canvas.extras=true;canvas.render();
    require(contains_text("Example board") && image_count({0x33,0x66,0x99,0xff})==1,"Extras master did not restore overlays");
    auto groups=art.document().countGroups;groups[0].visible=false;
    require(art.set_document_count_groups(groups,art.revision(),art.history_generation()) &&
            image_count({0x33,0x66,0x99,0xff})==0 && art.undo() && image_count({0x33,0x66,0x99,0xff})==1,
            "Count edits or undo did not republish overlays");
    require(canvas.set_view_flipped(true) && image_count({0x33,0x66,0x99,0xff})==1,"Flipping lost count overlay");
    require(canvas.set_view_flipped(false),"Cannot restore view orientation");
    canvas.tool="rect-marquee";canvas.snap_settings.enabled=false;
    const auto v=canvas.viewport();using K=ii::gui::WidgetInputKind;
    require(canvas.input({.kind=K::pointer_down,.x=v.x+45*v.scale,.y=v.y+35*v.scale,.buttons=1}).has_value() &&
            canvas.input({.kind=K::pointer_move,.x=v.x+50*v.scale,.y=v.y+40*v.scale,.buttons=1}).has_value(),
            "Cannot deliver guide gesture");
    const auto purple=Color::purple;
    const std::array<std::uint8_t,4> guide{std::uint8_t(std::lround(purple.red*255)),std::uint8_t(std::lround(purple.green*255)),
                                           std::uint8_t(std::lround(purple.blue*255)),std::uint8_t(std::lround(purple.alpha*255))};
    require(image_count(guide)>0,"Aligned drag did not publish smart guides");
    canvas.smart_guides_visible=false;canvas.render();require(image_count(guide)==0,"Smart guide toggle did not hide guides");
    canvas.cancel_interaction();
}
#endif
}
int main(int argc,char **argv) try {
    menu_contract();guide_contract();
#if CONGREGATION_EXTRAS_VIEW_TEST
    require(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary{std::filesystem::path{argv[1]}};
    require(temporary.isValid(),"Cannot allocate extras fixture");view_contract(temporary.path());
#endif
    std::cout<<"VIEW_EXTRAS_OK\n";return 0;
} catch(const std::exception &error){std::cerr<<error.what()<<'\n';return 1;}

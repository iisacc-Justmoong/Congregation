#include <Application/AppMenu.h>
#include <Canvas/Artwork.h>
#include <Canvas/TextRasterization.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
const RasterAsset* selected(const Artwork& art) {
    const auto* layer=findLayer(art.document(),art.selected());
    const auto* source=layer ? staticLayerSource(*layer) : nullptr;
    return source ? findRasterAsset(art.document(),source->assetId) : nullptr;
}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
    for(auto& item:menu){if(item.id==id)return &item;if(auto* found=find(item.children,id))return found;}
    return nullptr;
}
}
int main(int argc,char** argv) try {
    require(argc==2,"A resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    require(temporary.isValid(),"Cannot allocate test resources");
    Artwork art(temporary.path());require(art.create(8,8),"Cannot create the artwork");
    TextRasterSource first{"Text","Pretendard",16,0xff1020a0};
    auto pixels=makeRasterLayer(3,2,0x801020a0);
    require(art.import_pixels(pixels,"Text",1,2,std::nullopt,first),"Cannot insert the text layer");
    const auto id=art.selected();const auto* initial=selected(art);
    require(initial && initial->textSource && *initial->textSource==first,"Text source was not retained");
    const auto visual=renderFrame(art.document(),0);require(visual.ok(),"Cannot render the text source");
    TextRasterSource second{"Changed","Pretendard",20,0xff203040};
    require(art.replace_text_layer(makeRasterLayer(3,2,0xff203040),second,art.revision()) &&
            art.selected()==id && selected(art)->textSource->text=="Changed","Cannot replace the text source");
    require(art.undo() && selected(art)->textSource->text=="Text" && art.redo() &&
            selected(art)->textSource->text=="Changed","Text edit did not undo and redo");
    require(art.undo() && selected(art)->textSource->text=="Text","Cannot restore original text before rasterizing");
    require(art.rasterize_layer_content(LayerRasterizationMode::type,0),"Type rasterization failed");
    const auto after=renderFrame(art.document(),0);
    require(selected(art) && !selected(art)->textSource && after.ok() && after.pixels.pixels==visual.pixels.pixels,
            "Type rasterization changed the appearance or retained its source");
    require(art.undo() && selected(art)->textSource && art.redo() && !selected(art)->textSource,
            "Type rasterization did not preserve history");
    require(!art.rasterize_layer_content(LayerRasterizationMode::type,0),"An ordinary bitmap was accepted as type");

    const auto rendered=render_text_layer(first,64,32,2048);
    require(rendered && rendered->pixels.size()==2048 &&
            std::ranges::any_of(rendered->pixels,[](auto pixel){return (pixel>>24)!=0;}),"Native text produced no visible preview");
    require(!render_text_layer(first,64,32,2047),"Native text ignored its pixel budget");
    using congregation::ui::Action;
    for(const auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                   ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        Action called=Action::quit;auto dispatch=[&](Action value){called=value;};
        auto menu=application_menu(dispatch,host);
        configure_rasterize_content_menu(menu,dispatch,{false,false,false,false},true);
        auto* item=find(menu,"rasterize-type");require(item && item->enabled && item->triggered,"Type is unavailable");
        item->triggered();require(called==Action::rasterize_type,"Type dispatched another action");
        configure_rasterize_content_menu(menu,dispatch,{false,false,false,false},false);
        item=find(menu,"rasterize-type");require(item && !item->enabled && !item->triggered,"Type retained a stale callback");
    }
    return 0;
} catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}

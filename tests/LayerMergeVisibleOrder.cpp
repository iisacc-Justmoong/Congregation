#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// Render an explicit world-space region so pixels outside the original finite
// canvas are checked as well as the normal on-canvas image.
FrameRenderResult complete_frame(Document document) {
    const CanvasRegion region{{0,0},{6,1}};
    document.canvasMode=CanvasMode::Infinite;
    document.infiniteCanvas.origin=region.origin;
    document.extent=region.extent;
    document.formatVersion.minor=CurrentFormatMinor;
    return renderFrameRegion(document,0,region,region.extent,RasterSampling::Nearest);
}
}

int main(int argc,char** argv) try {
    require(argc==2,"an isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory{std::filesystem::path(argv[1])};
    require(directory.isValid(),"cannot create the merge test directory");
    Document document;document.extent={4,1};
    auto base=makeRasterLayer(4,1,0);base.pixels[0]=0xffff0000U;
    auto upper=makeRasterLayer(4,1,0);upper.pixels[3]=0xff00ff00U;
    document.assets.emplace_back(RasterAsset{"base-pixels",std::move(base)});
    document.assets.emplace_back(RasterAsset{"upper-pixels",std::move(upper)});
    document.assets.emplace_back(RasterAsset{"hidden-pixels",makeRasterLayer(4,1,0xff0000ffU)});
    document.layers.emplace_back(StaticBitmapLayer{{"base","Base"},StaticSource{"base-pixels"}});
    LayerProperties middle{"hidden-middle","Hidden middle"};middle.visible=false;
    document.layers.emplace_back(StaticBitmapLayer{middle,StaticSource{"hidden-pixels"}});
    LayerProperties shifted{"upper","Upper"};shifted.transform.translationX=2;
    document.layers.emplace_back(StaticBitmapLayer{shifted,StaticSource{"upper-pixels"}});
    LayerProperties top{"hidden-top","Hidden top"};top.visible=false;
    document.layers.emplace_back(StaticBitmapLayer{top,StaticSource{"hidden-pixels"}});
    Artwork artwork(directory.path());
    require(artwork.replace(document) && artwork.select("upper"),"cannot create the merge fixture");
    const auto before=artwork.snapshot();const auto pixels=complete_frame(artwork.document());
    require(pixels.ok() && artwork.merge_visible(),"cannot merge visible layers");
    const auto& layers=artwork.document().layers;
    require(layers.size()==3 && layerProperties(layers[0]).name=="Base" &&
            layerProperties(layers[1]).id=="hidden-middle" && layerProperties(layers[2]).id=="hidden-top" &&
            !layerProperties(layers[1]).visible && !layerProperties(layers[2]).visible,
            "the merged base or hidden-layer ordering changed");
    const auto merged=complete_frame(artwork.document());
    require(merged.ok() && merged.pixels.pixels==pixels.pixels.pixels && merged.pixels.pixels[5]==0xff00ff00U,
            "visible merge lost content outside the canvas");
    const auto after=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==after,
            "visible merge did not use one undoable transaction");
    std::cout<<"LAYER_MERGE_VISIBLE_ORDER_OK\n";
    return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

#include <Canvas/Artwork.h>
#include <Canvas/LayerFixedTransform.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

// The selected mask has its own transform. A fixed flip must be one undoable
// document change and must not move its parent layer or change mask selection.
int main(int argc, char** argv) {
    require(argc==2,"An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(),"Cannot create the mask fixture");
    Document document;
    document.extent={2,1};
    auto pixels=makeRasterLayer(2,1,0xff123456U);
    pixels.pixels[1]=0xffabcdefU;
    document.assets.emplace_back(RasterAsset{"pixels",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"pixels"}});
    Artwork artwork(directory.path());
    require(artwork.replace(std::move(document)) && artwork.select("layer") &&
            artwork.create_layer_mask(0,LayerMaskInitialization::reveal_all) &&
            artwork.select_layer_mask("layer"),"Cannot select the raster mask");
    const auto before=artwork.snapshot();
    const auto parent=layerProperties(*findLayer(artwork.document(),"layer")).transform;
    require(artwork.transform_fixed_active_target(FixedLayerTransform::flip_horizontal,0),"Mask flip failed");
    const auto& properties=layerProperties(*findLayer(artwork.document(),"layer"));
    require(properties.transform.m11==parent.m11 && properties.transform.m12==parent.m12 &&
            properties.transform.m21==parent.m21 && properties.transform.m22==parent.m22 &&
            properties.transform.translationX==parent.translationX &&
            properties.transform.translationY==parent.translationY && properties.appearance.rasterMask &&
            properties.appearance.rasterMask->transform.m11==-1 && artwork.layer_mask_selected(),
            "Mask flip changed its parent or failed to retain selection");
    const auto after=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==after,
            "Mask flip was not one reversible edit");

    // The same command follows a pixel selection when the layer is the target.
    // Its raster change and selection are committed as one reversible edit.
    require(artwork.select("layer") &&
            artwork.set_selection(SelectionGeometry::Rectangle,{0,0},{2,1}),
            "Cannot select raster pixels");
    const auto selected_before=artwork.snapshot();
    require(artwork.transform_fixed_active_target(FixedLayerTransform::flip_horizontal,0),
            "Selected pixel flip failed");
    const auto frame=renderFrame(artwork.document(),0);
    require(frame.ok() && frame.pixels.pixels[0]==0xffabcdefU && frame.pixels.pixels[1]==0xff123456U &&
            artwork.has_selection(),"Selected pixel flip did not preserve its target");
    const auto selected_after=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==selected_before &&
            artwork.redo() && artwork.snapshot()==selected_after,
            "Selected pixel flip was not one reversible edit");

    // With no selection the same menu path still uses whole-layer geometry.
    require(artwork.clear_selection(),"Cannot clear the pixel selection");
    const auto layer_before=artwork.snapshot();
    require(artwork.transform_fixed_active_target(FixedLayerTransform::flip_horizontal,0) &&
            layerProperties(*findLayer(artwork.document(),"layer")).transform.m11==-1 &&
            artwork.undo() && artwork.snapshot()==layer_before,
            "Whole-layer menu transform was not reversible");
    return 0;
}

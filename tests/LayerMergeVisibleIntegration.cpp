#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// The controller must preserve hidden layers even when they separate visible
// layers in the compositing stack, including their relative stack order.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Render a detached infinite view to check off-canvas pixels as well.
FrameRenderResult complete_frame(Document document, FrameIndex frame) {
    const CanvasRegion region{{0, 0}, {3, 1}};
    document.canvasMode = CanvasMode::Infinite;
    document.infiniteCanvas.origin = region.origin;
    document.extent = region.extent;
    document.formatVersion.minor = CurrentFormatMinor;
    return renderFrameRegion(document, frame, region, region.extent, RasterSampling::Nearest);
}
Document fixture() {
    Document doc; doc.extent = {2, 1}; doc.timeline.frameCount = 2;
    auto first = makeRasterLayer(2, 1, 0); first.pixels[0] = 0x80ff0000U;
    auto second = makeRasterLayer(2, 1, 0); second.pixels[0] = 0x4000ff00U;
    auto upper = makeRasterLayer(2, 1, 0); upper.pixels[1] = 0x800000ffU;
    doc.assets.emplace_back(RasterAsset{"first", std::move(first)});
    doc.assets.emplace_back(RasterAsset{"second", std::move(second)});
    doc.assets.emplace_back(RasterAsset{"upper", std::move(upper)});
    doc.assets.emplace_back(RasterAsset{"hidden", makeRasterLayer(2, 1, 0xffff00ffU)});
    DynamicBitmapContent animated; animated.frameIndices = {0, 1};
    doc.layers.emplace_back(DynamicBitmapLayer{{"base", "Visible base"}, std::move(animated)});
    LayerProperties between{"between", "Hidden between"}; between.visible = false;
    doc.layers.emplace_back(StaticBitmapLayer{between, StaticSource{"hidden"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"upper-layer", "Upper"}, StaticSource{"upper"}});
    LayerProperties top{"hidden-top", "Hidden top"}; top.visible = false;
    doc.layers.emplace_back(StaticBitmapLayer{top, StaticSource{"hidden"}});
    doc.frames = {{0, {{"base", "first"}}}, {1, {{"base", "second"}}}};
    return doc;
}
}

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    check(directory.isValid(), "cannot create visible merge directory");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("upper-layer") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}), "cannot create visible merge fixture");
    const auto saved = directory.path() / "visible-source.iisc";
    check(art.save(saved), "cannot save visible merge fixture");
    const auto source = iiFileProvider::native::File::read(saved);
    const auto before = art.snapshot(); const auto selection = art.selection_mask_handle();
    const auto frame0 = renderFrame(art.document(), 0); const auto frame1 = renderFrame(art.document(), 1);
    check(art.merge_visible(), "visible merge failed");
    const auto& layers = art.document().layers;
    check(layers.size() == 3 && layerProperties(layers[0]).name == "Visible base" &&
          layerProperties(layers[1]).id == "between" && layerProperties(layers[2]).id == "hidden-top" &&
          !layerProperties(layers[1]).visible && !layerProperties(layers[2]).visible &&
          findAsset(art.document(), "hidden") && art.selection_mask_handle() == selection,
          "visible merge did not preserve hidden layers and their ordering");
    check(frame0.ok() && frame1.ok() && renderFrame(art.document(), 0).pixels.pixels == frame0.pixels.pixels &&
          renderFrame(art.document(), 1).pixels.pixels == frame1.pixels.pixels,
          "visible merge changed a transparent frame composite");
    check(iiFileProvider::native::File::read(saved) == source, "visible merge changed the saved source");
    const auto after = art.snapshot();
    check(art.undo() && art.snapshot() == before && art.selected() == "upper-layer" &&
          art.selection_mask_handle() == selection && art.redo() && art.snapshot() == after,
          "visible merge was not one reversible transaction");

    auto outside = fixture(); layerProperties(outside.layers[2]).transform.translationX = 1;
    Artwork shifted(directory.path());
    check(shifted.replace(std::move(outside)), "cannot create outside visible merge fixture");
    const auto shifted_before = shifted.snapshot();
    const auto outside_frame0 = complete_frame(shifted.document(), 0);
    const auto outside_frame1 = complete_frame(shifted.document(), 1);
    check(outside_frame0.ok() && outside_frame1.ok() && outside_frame0.pixels.pixels[2] != 0,
          "the fixture has no visible pixels outside the canvas");
    check(shifted.merge_visible(), "visible merge with outside pixels failed");
    const auto outside_after0 = complete_frame(shifted.document(), 0);
    const auto outside_after1 = complete_frame(shifted.document(), 1);
    check(outside_after0.ok() && outside_after1.ok() &&
          outside_after0.pixels.pixels == outside_frame0.pixels.pixels &&
          outside_after1.pixels.pixels == outside_frame1.pixels.pixels,
          "visible merge discarded outside pixels");
    check(shifted.undo() && shifted.snapshot() == shifted_before,
          "outside visible merge was not reversible");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("base", LayerLock::Structure);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_doc)), "cannot create locked visible merge fixture");
    const auto locked_before = locked.snapshot();
    check(!locked.merge_visible() && locked.snapshot() == locked_before && !locked.can_undo(),
          "visible merge changed a locked document");
    std::cout << "LAYER_MERGE_VISIBLE_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

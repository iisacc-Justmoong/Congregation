#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Stop on the first externally observable contract violation.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Inspect a detached infinite view so the assertion covers pixels outside the
// persisted finite canvas without changing the artwork being tested.
FrameRenderResult complete_frame(Document document, FrameIndex frame) {
    const CanvasRegion region{{0, 0}, {3, 1}};
    document.canvasMode = CanvasMode::Infinite;
    document.infiniteCanvas.origin = region.origin;
    document.extent = region.extent;
    document.formatVersion.minor = CurrentFormatMinor;
    return renderFrameRegion(document, frame, region, region.extent, RasterSampling::Nearest);
}

// The active layer is above an animated bitmap; a separate hidden layer must
// survive the operation untouched, even though it is absent from the composite.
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
    doc.layers.emplace_back(DynamicBitmapLayer{{"base", "Lower name"}, std::move(animated)});
    doc.layers.emplace_back(StaticBitmapLayer{{"upper-layer", "Upper"}, StaticSource{"upper"}});
    LayerProperties hidden{"hidden-layer", "Hidden"}; hidden.visible = false;
    doc.layers.emplace_back(StaticBitmapLayer{hidden, StaticSource{"hidden"}});
    doc.frames = {{0, {{"base", "first"}}}, {1, {{"base", "second"}}}};
    return doc;
}
}

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    check(directory.isValid(), "cannot create merge test directory");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("upper-layer") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}), "cannot create merge fixture");
    const auto saved = directory.path() / "merge-source.iisc";
    check(art.save(saved), "cannot save source fixture");
    const auto saved_bytes = iiFileProvider::native::File::read(saved);
    const auto before = art.snapshot();
    const auto selection = art.selection_mask_handle();
    const auto frame0 = renderFrame(art.document(), 0);
    const auto frame1 = renderFrame(art.document(), 1);
    check(art.merge_down(), "merge down failed");
    check(art.document().layers.size() == 2 && art.selected() != "upper-layer" &&
          layerProperties(art.document().layers[0]).name == "Lower name" &&
          layerProperties(art.document().layers[1]).id == "hidden-layer" &&
          !layerProperties(art.document().layers[1]).visible &&
          findAsset(art.document(), "hidden") && art.selection_mask_handle() == selection,
          "merge did not retain the hidden layer, lower name or pixel selection");
    check(frame0.ok() && frame1.ok() && renderFrame(art.document(), 0).pixels.pixels == frame0.pixels.pixels &&
          renderFrame(art.document(), 1).pixels.pixels == frame1.pixels.pixels,
          "merge changed the transparent frame composites");
    check(iiFileProvider::native::File::read(saved) == saved_bytes, "merge changed the saved source");
    const auto after = art.snapshot();
    check(art.undo() && art.snapshot() == before && art.selected() == "upper-layer" &&
          art.selection_mask_handle() == selection && art.redo() && art.snapshot() == after,
          "merge was not one reversible transaction");

    auto all_doc = fixture(); layerProperties(all_doc.layers.back()).visible = true;
    Artwork all_layers(directory.path());
    check(all_layers.replace(std::move(all_doc)) && all_layers.select_all_layers(), "cannot select all merge layers");
    const auto all_before = all_layers.snapshot();
    const auto all_frame = renderFrame(all_layers.document(), 0);
    check(all_layers.merge_selected_layers() && all_layers.document().layers.size() == 1 &&
          renderFrame(all_layers.document(), 0).pixels.pixels == all_frame.pixels.pixels,
          "Merge Layers ignored part of the multiple-layer selection");
    check(all_layers.undo() && all_layers.snapshot() == all_before, "multi-layer merge was not reversible");

    auto outside = fixture();
    layerProperties(outside.layers[1]).transform.translationX = 1;
    Artwork shifted(directory.path());
    check(shifted.replace(std::move(outside)) && shifted.select("upper-layer"), "cannot create outside fixture");
    const auto outside_before = shifted.snapshot();
    const auto outside_frame0 = complete_frame(shifted.document(), 0);
    const auto outside_frame1 = complete_frame(shifted.document(), 1);
    check(outside_frame0.ok() && outside_frame1.ok() && outside_frame0.pixels.pixels[2] != 0,
          "the fixture has no visible pixels outside the canvas");
    check(shifted.merge_down(), "merge with outside pixels failed");
    const auto outside_after0 = complete_frame(shifted.document(), 0);
    const auto outside_after1 = complete_frame(shifted.document(), 1);
    check(outside_after0.ok() && outside_after1.ok() &&
          outside_after0.pixels.pixels == outside_frame0.pixels.pixels &&
          outside_after1.pixels.pixels == outside_frame1.pixels.pixels,
          "merge lost pixels outside the canvas");
    check(shifted.undo() && shifted.snapshot() == outside_before,
          "outside merge was not reversible");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("base", LayerLock::Structure);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_doc)) && locked.select("upper-layer"), "cannot create locked fixture");
    const auto locked_before = locked.snapshot();
    check(!locked.merge_down() && locked.snapshot() == locked_before && !locked.can_undo(),
          "merge changed a structurally locked document");

    auto hidden_doc = fixture(); layerProperties(hidden_doc.layers[0]).visible = false;
    Artwork hidden(directory.path());
    check(hidden.replace(std::move(hidden_doc)) && hidden.select("upper-layer"), "cannot create hidden fixture");
    const auto hidden_before = hidden.snapshot();
    check(!hidden.merge_down() && hidden.snapshot() == hidden_before, "merge consumed a hidden lower layer");
    std::cout << "LAYER_MERGE_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

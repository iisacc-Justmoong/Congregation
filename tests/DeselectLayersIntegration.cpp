#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

// The resource directory is caller-owned; this test creates and removes only
// its own temporary fixture. No native application window is constructed.
int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot allocate fixture resources");
    Document doc; doc.extent = {8, 8};
    doc.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(8, 8, 0xff123456U)});
    doc.assets.emplace_back(RasterAsset{"mask", makeRasterLayer(8, 8, 0xffffffffU)});
    doc.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"pixels"}});
    LayerMask mask; mask.assetId = "mask";
    layerProperties(doc.layers.back()).appearance.rasterMask = mask;
    Artwork art(directory.path());
    check(art.replace(std::move(doc)) && art.apply_selection_mask(
        RasterMask{{8, 8}, std::vector<std::uint8_t>(64, 127)}), "cannot prepare selection");
    const auto source = directory.path() / "saved.iisc";
    check(art.save(source), "cannot save fixture");
    const auto saved = iiFileProvider::native::File::read(source);
    check(art.rename("layer", "First") && art.rename("layer", "Second") && art.undo(),
          "cannot prepare both history branches");
    check(art.select_layer_mask("layer") && art.layer_mask_selected(), "cannot select mask");
    const auto before = art.snapshot();
    const auto selection = art.selection_mask_handle();
    const auto revision = art.revision();
    const auto undo = art.can_undo(), redo = art.can_redo();
    int events = 0;
    art.selection_changed = [&events] { ++events; };
    check(art.deselect_layers(), "cannot deselect layers");
    check(art.selected().empty() && !art.layer_mask_selected() && events == 1 &&
          art.snapshot() == before && art.revision() == revision && art.selection_mask_handle() == selection &&
          art.can_undo() == undo && art.can_redo() == redo &&
          iiFileProvider::native::File::read(source) == saved,
          "layer deselection changed document, pixel selection, file or histories");
    check(art.deselect_layers() && events == 1, "repeated deselection was not a no-op");
    check(art.select("layer") && art.selected() == "layer" && !art.layer_mask_selected(),
          "cannot reselect layer content after deselection");
    BitmapBrush brush; brush.size = 2; brush.argb = 0xffabcdefU;
    check(art.begin({3, 3}, 1, brush), "cannot start a stroke");
    const auto active = art.snapshot();
    check(!art.deselect_layers() && art.stroke_active() && art.selected() == "layer" && art.snapshot() == active,
          "deselection interrupted an active stroke");
    art.cancel();
    check(art.undo() && art.redo() && art.snapshot() == before,
          "deselection changed the existing history branches");
    // All Layers is a session selection, never a pixel mask or file edit.
    Document all_doc; all_doc.extent = {8, 8};
    all_doc.assets.emplace_back(RasterAsset{"low-pixels", makeRasterLayer(8, 8, 0xff000001U)});
    all_doc.assets.emplace_back(RasterAsset{"high-pixels", makeRasterLayer(8, 8, 0xff000002U)});
    all_doc.assets.emplace_back(RasterAsset{"all-mask", makeRasterLayer(8, 8, 0xffffffffU)});
    all_doc.layers.emplace_back(StaticBitmapLayer{{"low", "Lower"}, StaticSource{"low-pixels"}});
    LayerProperties high{"high", "Upper"}; high.visible = false;
    all_doc.layers.emplace_back(StaticBitmapLayer{high, StaticSource{"high-pixels"}});
    LayerMask all_mask; all_mask.assetId = "all-mask";
    layerProperties(all_doc.layers.front()).appearance.rasterMask = all_mask;
    all_doc.audioTracks.push_back({"sound", "Sound"});
    Artwork multiple(directory.path());
    check(multiple.replace(std::move(all_doc)) && multiple.apply_selection_mask(
        RasterMask{{8, 8}, std::vector<std::uint8_t>(64, 127)}) &&
        multiple.select_layer_mask("low"), "cannot prepare multiple selection");
    const auto all_before = multiple.snapshot();
    const auto all_pixels = multiple.selection_mask_handle();
    const auto all_revision = multiple.revision();
    const auto all_undo = multiple.can_undo(), all_redo = multiple.can_redo();
    int all_events = 0; multiple.selection_changed = [&all_events] { ++all_events; };
    check(multiple.select_all_layers() && multiple.selected() == "low" &&
          multiple.selected_layers() == std::vector<std::string>{"low", "high"} &&
          !multiple.layer_mask_selected() && multiple.selection_mask_handle() == all_pixels &&
          multiple.snapshot() == all_before && multiple.revision() == all_revision &&
          multiple.can_undo() == all_undo && multiple.can_redo() == all_redo && all_events == 1,
          "all layers did not retain the active layer and document state");
    check(multiple.select_all_layers() && all_events == 1, "repeated all layers changed selection");
    check(multiple.translate_selected_layers(2, 1) &&
          layerProperties(*findLayer(multiple.document(), "low")).transform.translationX == 2 &&
          layerProperties(*findLayer(multiple.document(), "high")).transform.translationX == 2 &&
          layerProperties(*findLayer(multiple.document(), "low")).transform.translationY == 1 &&
          layerProperties(*findLayer(multiple.document(), "high")).transform.translationY == 1,
          "a multi-layer move failed to move every selected layer together");
    check(multiple.undo() && multiple.snapshot() == all_before &&
          multiple.selected_layers() == std::vector<std::string>{"low", "high"},
          "multi-layer move was not one undoable transaction");
    auto locked_doc = multiple.document();
    locked_doc.relations.locks.setLayer("high", LayerLock::Transform);
    Artwork locked_multiple(directory.path());
    check(locked_multiple.replace(std::move(locked_doc)) && locked_multiple.select_all_layers(),
          "cannot prepare a locked multiple-selection fixture");
    const auto locked_before = locked_multiple.snapshot();
    check(!locked_multiple.translate_selected_layers(2, 1) && locked_multiple.snapshot() == locked_before &&
          !locked_multiple.can_undo(), "a rejected multi-layer move partially changed the document");
    check(multiple.select("high") && multiple.selected_layers() == std::vector<std::string>{"high"},
          "individual selection did not replace the set");
    check(multiple.select("sound") && multiple.select_all_layers() && multiple.selected() == "high" &&
          multiple.selected_layers() == std::vector<std::string>{"low", "high"},
          "all layers included audio or did not choose the top layer");
    check(multiple.deselect_layers() && multiple.selected_layers().empty() && multiple.selected().empty(),
          "deselect did not clear the entire layer selection");
    check(multiple.select_all_layers() && multiple.selected() == "high", "all layers did not restore an active layer");
    BitmapBrush locked_brush; locked_brush.size = 2; locked_brush.argb = 0xffffffffU;
    check(multiple.select("low") && multiple.begin({3, 3}, 1, locked_brush), "cannot begin selection guard stroke");
    const auto stroke_before = multiple.snapshot();
    check(!multiple.select_all_layers() && multiple.stroke_active() && multiple.snapshot() == stroke_before &&
          multiple.selected_layers() == std::vector<std::string>{"low"}, "all layers interrupted an active stroke");
    multiple.cancel();
    check(multiple.select("high") && multiple.select_all_layers(), "cannot prepare multi-layer command guard");
    const auto clipping_before = multiple.snapshot();
    check(!multiple.set_clipping_mask(true) && multiple.snapshot() == clipping_before &&
          multiple.selected_layers().size() == 2, "clipping changed only part of a multiple selection");
    check(!multiple.duplicate_layer() && !multiple.remove_layer() && multiple.snapshot() == clipping_before &&
          multiple.selected_layers().size() == 2, "a single-layer command partially changed a multiple selection");
    std::cout << "DESELECT_LAYERS_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

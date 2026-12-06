#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// Tests own their document and isolated temporary files; no native window or
// operating-system clipboard is accessed.
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
Document fixture() {
    Document document; document.extent = {3, 1};
    auto pixels = makeRasterLayer(3, 1, 0xff112233U);
    pixels.pixels[1] = 0x80123456U; pixels.pixels[2] = 0x00abcdefU;
    document.assets.emplace_back(RasterAsset{"shared", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"bottom", "Other"}, StaticSource{"shared"}});
    document.layers.emplace_back(StaticBitmapLayer{{"top", "Selected"}, StaticSource{"shared"}});
    return document;
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create the transparency fixture");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("top") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}), "cannot prepare layer");
    const auto before = art.snapshot(); const auto selection = art.selection_mask_handle();
    const auto before_render = renderFrame(art.document(), 0);
    check(art.create_mask_from_transparency(), "cannot convert layer transparency to a mask");
    const auto* top = findLayer(art.document(), "top");
    const auto* source = staticLayerSource(*top);
    const auto* content = source ? findRasterAsset(art.document(), source->assetId) : nullptr;
    const auto& descriptor = layerProperties(*top).appearance.rasterMask;
    const auto* mask = descriptor ? findRasterAsset(art.document(), descriptor->assetId) : nullptr;
    const auto* shared = findRasterAsset(art.document(), "shared");
    check(content && mask && shared && source->assetId != "shared" &&
          content->pixels.pixels == std::vector<std::uint32_t>{0xff112233U, 0xff123456U, 0xffabcdefU} &&
          mask->pixels.pixels == std::vector<std::uint32_t>{0xffffffffU, 0xff808080U, 0xff000000U} &&
          shared->pixels.pixels[1] == 0x80123456U && art.selection_mask_handle() == selection &&
          art.layer_mask_selected(), "transparency, shared pixels, selection or active target was not preserved");
    const auto after_render = renderFrame(art.document(), 0);
    check(before_render.ok() && after_render.ok() && before_render.pixels.pixels == after_render.pixels.pixels,
          "transparency conversion changed the visible composite");
    const auto after = art.snapshot();
    check(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after,
          "transparency conversion was not one reversible edit");
    const auto revision = art.revision();
    check(!art.create_mask_from_transparency() && art.snapshot() == after && art.revision() == revision,
          "a second mask replaced existing content");
    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("top", LayerLock::Pixels);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_doc)) && locked.select("top"), "cannot prepare locked layer");
    const auto locked_before = locked.snapshot();
    check(!locked.create_mask_from_transparency() && locked.snapshot() == locked_before,
          "transparency conversion changed a locked layer");
    std::cout << "LAYER_MASK_FROM_TRANSPARENCY_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

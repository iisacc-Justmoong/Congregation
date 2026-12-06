#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture(bool white) {
    Document doc; doc.extent = {1026, 2}; doc.timeline.frameCount = 2;
    auto image = makeRasterLayer(1026, 2, white ? 0x80ffbbbbU : 0x80bc0000U);
    image.pixels[3] = 0x00112233U; image.pixels[4] = 0xffabcdefU;
    doc.assets.emplace_back(RasterAsset{"asset", std::move(image)});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    return doc;
}
const RasterLayer& pixels(const Artwork& art, FrameIndex frame) {
    const auto* layer = findLayer(art.document(), "paint");
    const auto* asset = layer ? resolveAssetAt(art.document(), *layer, frame) : nullptr;
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) throw std::runtime_error("frame bitmap unavailable");
    return bitmap->pixels;
}
unsigned channel(std::uint32_t value, unsigned shift) { return (value >> shift) & 255U; }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create matte test resources");
    for (const bool white : {false, true}) {
        Artwork art(directory.path());
        auto document = fixture(white); std::vector<std::uint8_t> coverage(2052, 255);
        coverage[1] = 128; coverage[2] = 0; coverage[512] = 128;
        check(art.replace(std::move(document)) && art.apply_selection_mask(RasterMask{{1026, 2}, coverage}),
              "cannot prepare matte fixture");
        const auto before = art.snapshot();
        const auto original = pixels(art, 0).pixels, other = pixels(art, 1).pixels;
        const auto selection = art.selection_mask_handle();
        const auto operation = white ? ImmediateRasterFilter::remove_white_matte : ImmediateRasterFilter::remove_black_matte;
        check(art.apply_immediate_filter(operation, 0), "matte removal rejected a valid raster");
        const auto& result = pixels(art, 0).pixels;
        check(channel(result[0], 24) == 128 && channel(result[0], 16) >= 253 &&
              channel(result[0], 8) <= 2 && channel(result[0], 0) <= 2,
              "matte removal did not recover the red foreground");
        check(result[2] == original[2] && result[3] == 0x00112233U && result[4] == 0xffabcdefU,
              "matte removal changed unselected, transparent or opaque pixels");
        check(channel(result[1], 24) == 128 && channel(result[512], 24) == 128 &&
              result[1] == result[512] && result[0] == result[511] &&
              (white ? channel(result[1], 8) > channel(result[0], 8)
                     : channel(result[1], 16) < channel(result[0], 16)),
              "partial selection or a tile boundary changed matte removal");
        check(pixels(art, 1).pixels == other && art.selection_mask_handle() == selection,
              "matte removal changed another frame or the selection");
        const auto after = art.snapshot();
        check(after != before && art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after && art.undo(),
              "matte removal was not one reversible edit");
        check(art.can_redo() && !art.apply_immediate_filter(operation, 2) && art.snapshot() == before && art.can_redo(),
              "an invalid frame changed the document or redo");
        auto locked_doc = fixture(white); locked_doc.relations.locks.setLayer("paint", LayerLock::Pixels);
        Artwork locked(directory.path()); check(locked.replace(std::move(locked_doc)), "cannot prepare locked layer");
        const auto locked_before = locked.snapshot();
        check(!locked.apply_immediate_filter(operation, 0) && locked.snapshot() == locked_before,
              "matte removal ignored the pixel lock");
    }
    auto opaque = fixture(false);
    auto* raster = std::get_if<RasterAsset>(&opaque.assets[0]);
    for (auto& pixel : raster->pixels.pixels) pixel = 0xff123456U;
    Artwork no_change(directory.path()); check(no_change.replace(std::move(opaque)), "cannot prepare opaque layer");
    const auto revision = no_change.revision(), generation = no_change.history_generation();
    check(no_change.apply_immediate_filter(ImmediateRasterFilter::remove_black_matte, 0) &&
          no_change.revision() == revision && no_change.history_generation() == generation,
          "opaque matte removal was not a no-op");
    std::cout << "REMOVE_MATTE_ARTWORK_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

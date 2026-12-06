#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
Document fixture(std::uint32_t outside, std::uint32_t middle = 0xffffffffU) {
    Document doc; doc.extent = {3, 1};
    auto image = makeRasterLayer(3, 1, 0);
    image.pixels = {0xff000000U, middle, outside};
    doc.assets.emplace_back(RasterAsset{"asset", std::move(image)});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    return doc;
}
const RasterLayer& pixels(const Artwork& art) {
    const auto* layer = findLayer(art.document(), "paint");
    const auto* asset = layer ? resolveAssetAt(art.document(), *layer, 0) : nullptr;
    const auto* raster = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!raster) throw std::runtime_error("average fixture has no raster");
    return raster->pixels;
}
bool near(std::uint32_t pixel, unsigned alpha, unsigned gray) {
    return (pixel >> 24) == alpha &&
        std::abs(int((pixel >> 16) & 255U) - int(gray)) <= 1 &&
        std::abs(int((pixel >> 8) & 255U) - int(gray)) <= 1 &&
        std::abs(int(pixel & 255U) - int(gray)) <= 1;
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create average test resources");
    auto apply = [&](std::uint32_t outside) {
        Artwork art(directory.path());
        check(art.replace(fixture(outside)) && art.apply_selection_mask(RasterMask{{3, 1}, {255, 128, 0}}),
              "cannot prepare average fixture");
        const auto before = art.snapshot(); const auto selected = art.selection_mask_handle();
        check(art.apply_immediate_filter(ImmediateRasterFilter::average, 0), "average failed");
        const auto result = pixels(art).pixels;
        check(near(result[0], 255, 85) && near(result[1], 255, 170) && result[2] == outside,
              "average did not weight and blend the selected pixels");
        const auto after = art.snapshot();
        check(art.undo() && art.snapshot() == before && art.selection_mask_handle() == selected &&
              art.redo() && art.snapshot() == after, "average was not one reversible edit");
        return result;
    };
    const auto red = apply(0xffff0000U); const auto green = apply(0xff00ff00U);
    check(red[0] == green[0] && red[1] == green[1], "unselected pixels contaminated the average");

    Artwork alpha(directory.path());
    check(alpha.replace(fixture(0xff0000ffU, 0x80ffffffU)) &&
          alpha.apply_selection_mask(RasterMask{{3, 1}, {255, 255, 0}}) &&
          alpha.apply_immediate_filter(ImmediateRasterFilter::average, 0), "alpha-weighted average failed");
    check(near(pixels(alpha).pixels[0], 255, 85) && near(pixels(alpha).pixels[1], 128, 85) &&
          pixels(alpha).pixels[2] == 0xff0000ffU, "average ignored alpha weights or changed source alpha");

    // The mean spans multiple processing tiles; it must not be recomputed per
    // tile or depend on which tile contains the majority of bright pixels.
    Document wide; wide.extent = {1025, 1};
    auto row = makeRasterLayer(1025, 1, 0xff000000U);
    std::fill(row.pixels.begin() + 512, row.pixels.end(), 0xffffffffU);
    wide.assets.emplace_back(RasterAsset{"asset", std::move(row)});
    wide.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    Artwork spanning(directory.path());
    check(spanning.replace(std::move(wide)) && spanning.apply_immediate_filter(ImmediateRasterFilter::average, 0),
          "multi-tile average failed");
    check(near(pixels(spanning).pixels.front(), 255, 128) && near(pixels(spanning).pixels.back(), 255, 128),
          "average was calculated independently for separate tiles");

    auto invisible = fixture(0x00abcdefU, 0x00123456U);
    std::get<RasterAsset>(invisible.assets.front()).pixels.pixels[0] = 0x00654321U;
    Artwork empty(directory.path());
    check(empty.replace(std::move(invisible)), "cannot prepare transparent average fixture");
    const auto before = empty.snapshot(); const auto generation = empty.history_generation();
    check(empty.apply_immediate_filter(ImmediateRasterFilter::average, 0) && empty.snapshot() == before &&
          empty.history_generation() == generation, "transparent average created a document edit");
    std::cout << "AVERAGE_FILTER_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

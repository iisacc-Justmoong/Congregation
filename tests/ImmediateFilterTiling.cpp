#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiGraphicAdjust>
#include <iiSharedCanvas>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document make_document(int width, int height, std::vector<std::uint32_t> pixels) {
    Document document; document.extent = {width, height};
    auto raster = makeRasterLayer(width, height, 0); raster.pixels = std::move(pixels);
    document.assets.emplace_back(RasterAsset{"asset", std::move(raster)});
    document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    return document;
}
const RasterLayer& pixels(const Artwork& art) {
    const auto* layer = findLayer(art.document(), "paint");
    const auto* asset = layer ? resolveAssetAt(art.document(), *layer, 0) : nullptr;
    const auto* raster = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!raster) throw std::runtime_error("missing filtered raster");
    return raster->pixels;
}

// The reference invokes each SDK filter over the entire original image. It is
// intentionally unaware of the product's processing tile size or halo width.
std::vector<std::uint32_t> whole_frame(const RasterLayer& source, ImmediateRasterFilter operation,
                                       const std::vector<std::uint8_t>& coverage) {
    auto input = iiGraphicAdjust::fromArgb32(source.width, source.height, source.pixels);
    check(bool(input), "cannot create whole-frame reference");
    auto evaluate = [&]() -> iiGraphicAdjust::Result<iiGraphicAdjust::Image> {
        switch (operation) {
        case ImmediateRasterFilter::sharpen: return iiGraphicAdjust::filterSharpen(input->view());
        case ImmediateRasterFilter::sharpen_more: return iiGraphicAdjust::sharpenMore(input->view());
        case ImmediateRasterFilter::sharpen_edges: return iiGraphicAdjust::sharpenEdges(input->view());
        case ImmediateRasterFilter::blur: return iiGraphicAdjust::blur(input->view());
        case ImmediateRasterFilter::blur_more: return iiGraphicAdjust::blurMore(input->view());
        case ImmediateRasterFilter::despeckle: return iiGraphicAdjust::despeckle(input->view());
        case ImmediateRasterFilter::facet: return iiGraphicAdjust::facet(input->view());
        case ImmediateRasterFilter::fragment: return iiGraphicAdjust::fragment(input->view());
        case ImmediateRasterFilter::find_edges: return iiGraphicAdjust::findEdges(input->view());
        case ImmediateRasterFilter::solarize: return iiGraphicAdjust::solarize(input->view());
        case ImmediateRasterFilter::ntsc_colors: return iiGraphicAdjust::ntscColors(input->view());
        default: throw std::runtime_error("invalid seam test operation");
        }
    };
    auto filtered = evaluate(); check(bool(filtered), "whole-frame SDK filtering failed");
    auto converted = iiGraphicAdjust::toArgb32(filtered->view()); check(bool(converted), "reference conversion failed");
    auto expected = source.pixels;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto before = source.pixels[i], after = (*converted)[i];
        const double amount = coverage[i] / 255.0, a = (before >> 24) / 255.0, b = (after >> 24) / 255.0;
        if (!coverage[i]) continue;
        const double alpha = a * (1 - amount) + b * amount;
        const auto output_alpha = std::lround(alpha * 255.0);
        if (!output_alpha) { expected[i] = before & 0x00ffffffU; continue; }
        const auto channel = [&](int shift) {
            return std::uint32_t(std::lround((((before >> shift) & 255U) * a * (1 - amount) +
                                              ((after >> shift) & 255U) * b * amount) / alpha));
        };
        expected[i] = (std::uint32_t(output_alpha) << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0);
    }
    return expected;
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create tiled filter resources");
    const std::array operations{ImmediateRasterFilter::sharpen, ImmediateRasterFilter::sharpen_more,
        ImmediateRasterFilter::sharpen_edges, ImmediateRasterFilter::blur, ImmediateRasterFilter::blur_more,
        ImmediateRasterFilter::despeckle, ImmediateRasterFilter::facet, ImmediateRasterFilter::fragment,
        ImmediateRasterFilter::find_edges, ImmediateRasterFilter::solarize, ImmediateRasterFilter::ntsc_colors};
    for (const auto [width, height] : {std::pair{520, 12}, std::pair{12, 520}}) {
        std::vector<std::uint32_t> image(width * height);
        std::vector<std::uint8_t> mask(width * height);
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            const auto index = std::size_t(y) * width + x;
            const unsigned alpha = x % 13 == 0 ? 0 : x % 7 == 0 ? 128 : 255;
            image[index] = (alpha << 24) | (unsigned((x * 17 + y * 23) & 255) << 16) |
                           (unsigned((x * 29 + y * 11) & 255) << 8) | unsigned((x * 7 + y * 31) & 255);
            mask[index] = x % 11 == 0 ? 0 : x % 3 == 0 ? 128 : 255;
        }
        for (auto operation : operations) {
        Artwork art(directory.path());
        check(art.replace(make_document(width, height, image)) &&
              art.apply_selection_mask(RasterMask{{width, height}, mask}), "cannot prepare seam fixture");
        const auto expected = whole_frame(pixels(art), operation, mask);
        check(art.apply_immediate_filter(operation, 0), "seam filter failed");
        const auto& actual = pixels(art).pixels;
        for (std::size_t i = 0; i < actual.size(); ++i) for (int shift : {0, 8, 16, 24})
            check(std::abs(int((actual[i] >> shift) & 255U) - int((expected[i] >> shift) & 255U)) <= 1,
                  "tile edge differs from whole-frame SDK result");
        }
    }

    // A typical document beyond the previous 4-megapixel limit must perform a
    // real edit, not silently return success. Undo and redo remain available.
    constexpr int large_width = 2049, large_height = 2048;
    std::vector<std::uint32_t> large(std::size_t(large_width) * large_height, 0xffc8c8c8U);
    Artwork large_art(directory.path());
    check(large_art.replace(make_document(large_width, large_height, std::move(large))), "cannot prepare large raster");
    check(large_art.apply_immediate_filter(ImmediateRasterFilter::solarize, 0), "filter rejected a valid raster over 4 MP");
    check(pixels(large_art).pixels.front() == 0xff373737U && pixels(large_art).pixels.back() == 0xff373737U,
          "large raster was not fully filtered");
    check(large_art.undo() && pixels(large_art).pixels.front() == 0xffc8c8c8U &&
          large_art.redo() && pixels(large_art).pixels.back() == 0xff373737U,
          "large raster filter was not reversible");
    std::cout << "IMMEDIATE_FILTER_TILING_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

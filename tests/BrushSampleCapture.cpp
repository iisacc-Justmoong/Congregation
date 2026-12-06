#include <Canvas/SampledBrush.h>
#include <iiPaintEngine>
#include <iiSharedCanvas>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Fixtures and requests are isolated values; no window, user files or global
// brush catalog participate in these image-to-tip assertions.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
Document fixture() {
    Document document;
    document.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0);
    pixels.pixels = {0xff000000U, 0xffffffffU, 0xffff0000U, 0,
                     0x80000000U, 0xff000000U, 0xff000000U, 0};
    document.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    return document;
}
} // namespace

int main() try {
    auto document = fixture();
    const auto* source = std::get_if<RasterAsset>(&document.assets.front());
    const auto original_pixels = source->pixels.pixels;
    RasterMask selection{{4, 2}, {255, 255, 255, 0, 128, 0, 0, 0}};
    const auto original_selection = selection.alpha;
    BrushPreset base;
    base.name = "previous";
    auto sampled = capture_sampled_brush({document, &selection, nullptr, 0, base, "Sample", 2500, 64});
    require(sampled && sampled->preset.name == "Sample" && sampled->preset.tip.width == 3 &&
                sampled->preset.tip.height == 2 && sampled->preset.tip.mask.size() == 6,
            "The selected content did not become a named brush tip");
    const auto value = [&](std::size_t index) { return std::to_integer<int>(sampled->preset.tip.mask[index]); };
    require(value(0) == 255 && value(1) == 0 && value(2) == 201 &&
                value(3) == 64 && value(4) == 0 && value(5) == 0,
            "Brush coverage ignored luminance, transparency or selection alpha");
    require(source->pixels.pixels == original_pixels && selection.alpha == original_selection && base.name == "previous",
            "Brush capture changed caller-owned data");
    require(!capture_sampled_brush({document, nullptr, nullptr, 0, base, "Sample", 2500, 64}),
            "A missing selection was accepted");
    require(!capture_sampled_brush({document, &selection, nullptr, 1, base, "Sample", 2500, 64}),
            "An invalid frame was accepted");
    require(!capture_sampled_brush({document, &selection, nullptr, 0, base, "", 2500, 64}),
            "An empty brush name was accepted");
    require(!capture_sampled_brush({document, &selection, nullptr, 0, base, " \t\r\n", 2500, 64}),
            "A whitespace-only brush name was accepted");
    require(!capture_sampled_brush({document, &selection, nullptr, 0, base, "Sample", 2, 64}),
            "The explicit brush dimension limit was ignored");
    require(!capture_sampled_brush({document, &selection, nullptr, 0, base, "Sample", 2500, 2}),
            "The explicit sampling budget was ignored");
    std::cout << "BRUSH_SAMPLE_CAPTURE_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

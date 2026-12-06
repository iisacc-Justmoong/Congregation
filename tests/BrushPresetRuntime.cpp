#include <Application/BrushPresetRuntime.h>
#include <iiSharedCanvas>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
BrushPreset preset(std::byte coverage) {
    BrushPreset result; result.name = "Sample"; result.size = 8;
    result.tip.width = 2; result.tip.height = 2; result.tip.mask.assign(4, coverage);
    return result;
}
// Run an actual, headless bitmap stroke on an isolated in-memory document.
std::vector<std::uint32_t> stroke(const BrushState& state) {
    Document document; document.extent = {16, 16};
    document.assets.emplace_back(RasterAsset{"paint", makeRasterLayer(16, 16, 0)});
    BitmapEditor editor(document, "paint");
    BitmapBrush brush; brush.size = 8; brush.argb = 0xffe02010U;
    brush.pressureToOpacityEnabled = false; brush.engineState = state;
    check(editor.setBrush(brush), "sampled runtime state was rejected by the bitmap editor");
    check(editor.beginStroke({8, 8}, 1) && editor.endStroke({8, 8}, 1), "bitmap stroke failed");
    return editor.pixels()->pixels;
}
}
int main() try {
    BrushState current; current.rasterizer.argb = 0xff123456U; current.rasterizer.opacity = .5;
    current.rasterizer.proceduralTip = true; current.dynamics.pressureToSize = .7;
    auto opaque = apply_sampled_brush_tip(current, preset(std::byte{255}));
    auto empty = apply_sampled_brush_tip(current, preset(std::byte{0}));
    check(opaque && empty && opaque->rasterizer.brushWidth == 2 && opaque->rasterizer.brushHeight == 2 &&
          opaque->rasterizer.brushAlpha == std::vector<Types::Byte>(4, 255) &&
          !opaque->rasterizer.proceduralTip && opaque->rasterizer.normalizeTipSize,
          "the selected sampled mask did not become an engine tip");
    check(opaque->rasterizer.argb == current.rasterizer.argb && opaque->rasterizer.opacity == .5 &&
          opaque->dynamics.pressureToSize == .7 && current.rasterizer.proceduralTip,
          "applying a tip changed unrelated tool state or its input");
    const auto marked = stroke(*opaque), unmarked = stroke(*empty);
    check(std::any_of(marked.begin(), marked.end(), [](auto pixel) { return pixel != 0; }) &&
          std::all_of(unmarked.begin(), unmarked.end(), [](auto pixel) { return pixel == 0; }),
          "sampled tip coverage did not control actual paint pixels");
    auto invalid = preset(std::byte{255}); invalid.tip.mask.clear();
    check(!apply_sampled_brush_tip(current, invalid) && current.rasterizer.proceduralTip,
          "an invalid tip changed or replaced the current engine state");
    std::cout << "BRUSH_PRESET_RUNTIME_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

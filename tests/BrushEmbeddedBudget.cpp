#include <Canvas/SampledBrush.h>
#include <Document/LinkedAssetResolver.h>
#include <iiSharedCanvas>
#include <cstddef>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document wrap(Document source) {
    auto copied = LinkedAssetResolver::copy("embedded", source, 0);
    check(copied.ok(), "cannot construct the embedded-canvas fixture");
    Document outer; outer.extent = {4, 2};
    outer.assets.emplace_back(std::move(copied.asset));
    outer.layers.emplace_back(StaticBitmapLayer{{"linked", "Linked"}, StaticSource{"embedded"}});
    return outer;
}
}
int main() try {
    Document child; child.extent = {4, 2};
    child.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(4, 2, 0xff000000U)});
    child.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    auto outer = wrap(std::move(child));
    RasterMask selection{{4, 2}, {255, 255, 255, 255, 255, 255, 255, 255}};
    BrushPreset base;
    auto sampled = capture_sampled_brush({outer, &selection, nullptr, 0, base, "Linked", 2500, 64});
    check(sampled && sampled->preset.tip.mask.size() == 8 && sampled->preset.tip.mask.front() == std::byte{255},
          "a bounded embedded canvas was not included in the visible composite");
    auto repeated = outer;
    repeated.layers.emplace_back(StaticBitmapLayer{{"linked-2", "Linked again"}, StaticSource{"embedded"}});
    check(!capture_sampled_brush({repeated, &selection, nullptr, 0, base, "Repeated", 2500, 8}),
          "repeated embedded renders escaped the aggregate pixel budget");
    Document deeply_nested; deeply_nested.extent = {4, 2};
    for (int depth = 0; depth < 9; ++depth) deeply_nested = wrap(std::move(deeply_nested));
    check(!capture_sampled_brush({deeply_nested, &selection, nullptr, 0, base, "Nested", 2500, 1024}),
          "deeply nested embedded canvases escaped the depth limit");
    Document large; large.extent = {128, 128};
    auto oversized = wrap(std::move(large));
    check(!capture_sampled_brush({oversized, &selection, nullptr, 0, base, "Large", 2500, 64}),
          "an embedded render exceeded the explicit pixel budget");
    std::cout << "BRUSH_EMBEDDED_BUDGET_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

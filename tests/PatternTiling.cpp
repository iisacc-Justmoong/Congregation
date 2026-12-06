#include <Canvas/PatternTiling.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
} // namespace

int main() try {
    auto tile = makeRasterLayer(2, 2, 0);
    tile.pixels = {0xffff0000U, 0xff00ff00U, 0xff0000ffU, 0x80010203U};
    const auto original = tile.pixels;
    const CanvasRegion domain{{-2, -1}, {4, 3}};
    auto whole = tile_pattern({tile, domain, nullptr, nullptr, 64});
    check(whole && whole->region == domain && whole->pixels.width == 4 && whole->pixels.height == 3 &&
          whole->pixels.pixels == std::vector<std::uint32_t>{0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U,
                                                              0xff0000ffU, 0x80010203U, 0xff0000ffU, 0x80010203U,
                                                              0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U},
          "A saved tile did not repeat across the complete canvas");
    RasterMask selection{{4, 3}, {0, 0, 0, 0, 0, 128, 255, 0, 0, 255, 255, 0}};
    auto selected = tile_pattern({tile, domain, &selection, nullptr, 64});
    check(selected && selected->region.origin.x == -1 && selected->region.origin.y == 0 &&
          selected->pixels.width == 2 && selected->pixels.height == 2 &&
          selected->pixels.pixels == std::vector<std::uint32_t>{0x40010203U, 0xff0000ffU,
                                                                 0xff00ff00U, 0xffff0000U},
          "Pattern phase, selection bounds or partial alpha was lost");
    check(tile.pixels == original && selection.alpha[5] == 128,
          "Pattern application changed caller-owned input");
    const auto anchored = tile_pattern({tile, domain, &selection, nullptr, 64, CanvasOrigin{0, 0}});
    check(anchored && anchored->pixels.pixels == std::vector<std::uint32_t>{
              0x8000ff00U, 0xffff0000U, 0x80010203U, 0xff0000ffU},
          "An explicit canvas origin did not anchor selected pixels, including negative coordinates");
    auto invalid = tile; invalid.pixels.pop_back();
    check(!tile_pattern({invalid, domain, nullptr, nullptr, 64}) &&
          !tile_pattern({tile, domain, nullptr, nullptr, 3}),
          "A malformed tile or an exhausted work budget was accepted");
    RasterMask empty{{4, 3}, std::vector<std::uint8_t>(12)};
    check(!tile_pattern({tile, domain, &empty, nullptr, 64}), "An empty selection was accepted");
    std::cout << "PATTERN_TILING_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

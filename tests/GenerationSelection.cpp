#include <Generation/GenerationSelection.h>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace { void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); } }

int main() {
    const CanvasRegion domain{{-2, 4}, {4, 3}}, region{{-1, 5}, {2, 2}};
    auto dense = std::make_shared<RasterMask>(RasterMask{domain.extent, {0,0,0,0, 0,10,20,0, 0,30,40,0}});
    PixelSelectionIdentity selected{dense, {}};
    auto source = prepare_generation_selection(domain, region, std::vector<std::uint8_t>(16, 255), selected, 4);
    require(source && source->selection == std::vector<std::uint8_t>({10,20,30,40}), "Dense mask coordinates were not preserved");
    const auto tiled = TiledMask::fromRaster(domain, domain.origin, *dense);
    require(tiled.ok(), "Cannot construct a tiled fixture");
    selected = {{}, std::make_shared<TiledMask>(tiled.mask)};
    source = prepare_generation_selection(domain, region, std::vector<std::uint8_t>(16, 255), selected, 4);
    require(source && source->selection == std::vector<std::uint8_t>({10,20,30,40}), "Tiled mask coordinates were not preserved");
    require(!prepare_generation_selection(domain, region, std::vector<std::uint8_t>(16), selected, 3), "Work limit was ignored");
    selected = {};
    require(!prepare_generation_selection(domain, region, std::vector<std::uint8_t>(16), selected, 4), "Missing selection was accepted");
}

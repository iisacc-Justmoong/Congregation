#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main(int argc, char** argv) try {
    check(argc==2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create feather fixture");
    Artwork artwork(directory.path());
    check(artwork.create(5,5) && !artwork.feather_selection(1), "an absent selection must be rejected");
    RasterMask mask{{5,5},std::vector<std::uint8_t>(25)};mask.alpha[12]=255;
    check(artwork.apply_selection_mask(mask), "cannot create pixel selection");
    const auto document=artwork.snapshot();const auto revision=artwork.revision();
    check(artwork.feather_selection(1), "cannot feather a dense selection");
    const auto actual=artwork.selection_mask()->alpha;
    check(actual[12]>0 && actual[12]<255 && actual[11]>0 && actual[0]==0 &&
          artwork.snapshot()==document && artwork.revision()==revision,
          "feather did not soften selection only");
    check(artwork.undo() && artwork.selection_mask()->alpha==mask.alpha && artwork.can_redo(),
          "feather undo did not restore the original selection");
    check(artwork.feather_selection(0) && artwork.selection_mask()->alpha==mask.alpha && artwork.can_redo(),
          "zero feather destroyed a redo branch");
    check(!artwork.feather_selection(-1) && !artwork.feather_selection(257) &&
          !artwork.feather_selection(std::numeric_limits<double>::infinity()) &&
          !artwork.feather_selection(std::numeric_limits<double>::quiet_NaN()) &&
          artwork.selection_mask()->alpha==mask.alpha && artwork.can_redo(),
          "an invalid feather changed the selection or redo history");
    check(artwork.redo() && artwork.selection_mask()->alpha==actual, "feather redo was not exact");

    Document large;large.extent={9000,9000};
    large.assets.emplace_back(RasterAsset{"tiny",makeRasterLayer(1,1,0xffffffffU)});
    large.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"tiny"}});
    Artwork tiled(directory.path());
    check(tiled.replace(std::move(large)) && tiled.set_selection(SelectionGeometry::Rectangle,{20,20},{24,24},
          MaskOperation::Replace,{.antialias=false,.feather=0}), "cannot create tiled selection");
    const auto old=tiled.tiled_selection_handle();
    check(old && old->coverage(19,21)==0 && tiled.feather_selection(1), "cannot feather tiled selection");
    const auto softened=tiled.tiled_selection_handle();
    check(softened && softened->coverage(19,21)>0 && softened->coverage(20,21)<255,
          "tiled feather did not soften its boundary");
    check(tiled.undo() && tiled.tiled_selection_handle()->equivalent(*old) &&
          tiled.redo() && tiled.tiled_selection_handle()->equivalent(*softened),
          "tiled feather did not restore both exact selection states");
    std::cout << "SELECTION_FEATHER_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
Document fixture() {
    Document result;
    result.extent = {4, 4};
    result.assets.emplace_back(RasterAsset{"background", makeRasterLayer(4, 4, 0xffff0000U)});
    result.assets.emplace_back(RasterAsset{"paint", makeRasterLayer(4, 4, 0xff00ff00U)});
    result.layers.emplace_back(StaticBitmapLayer{{"background", "Background"}, StaticSource{"background"}});
    result.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"paint"}});
    return result;
}
}

// Copy returns detached selected-layer pixels in document coordinates. It
// does not acquire a system clipboard or publish a history transaction.
int main(int argc, char** argv) try {
    check(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(), "Cannot create test resources");
    Artwork art(temporary.path());
    check(art.replace(fixture()) && art.select("paint"), "Cannot prepare the selected layer");
    RasterMask selection{{4, 4}, std::vector<std::uint8_t>(16, 0)};
    selection.alpha[5] = 255;
    selection.alpha[6] = 128;
    check(art.apply_selection_mask(std::move(selection)), "Cannot prepare the selection");
    const auto before = art.snapshot();
    const auto revision = art.revision();
    auto copy = art.copy_selected_pixels(0);
    check(copy && copy->origin == CanvasOrigin{1, 1} && copy->pixels.width == 2 &&
          copy->pixels.height == 1 && copy->pixels.pixels[0] == 0xff00ff00U &&
          copy->pixels.pixels[1] == 0x8000ff00U,
          "Copy did not preserve selected-layer colors, partial coverage and document position");
    check(art.snapshot() == before && art.revision() == revision,
          "Copy changed the document or its revision");
    copy->pixels.pixels[0] = 0;
    check(art.snapshot() == before, "The copy aliases document pixel storage");
    check(!art.copy_selected_pixels(123456), "Copy accepted an invalid frame");
    check(art.clear_selection(), "Cannot clear the selection");
    copy = art.copy_selected_pixels(0);
    check(copy && copy->origin == CanvasOrigin{0, 0} && copy->pixels.width == 4 &&
          copy->pixels.height == 4 && copy->pixels.pixels[0] == 0xff00ff00U,
          "Copy without a selection did not return the selected layer");
    std::cout << "PASTE_SPECIAL_COPY_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

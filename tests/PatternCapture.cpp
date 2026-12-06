#include <Canvas/PatternCapture.h>
#include <Document/LinkedAssetResolver.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// All pixels and masks are owned by this fixture. No application, window,
// system clipboard or user document participates in capture.
Document document_fixture() {
    Document document;
    document.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0);
    pixels.pixels = {0xff000000U, 0xffff0000U, 0xff00ff00U, 0xffffffffU,
                     0xff0000ffU, 0xffffffffU, 0xff000000U, 0};
    document.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    return document;
}
Document embedded_fixture(Document child) {
    auto copied = LinkedAssetResolver::copy("embedded", child, 0);
    check(copied.ok(), "cannot construct an embedded pattern fixture");
    Document outer; outer.extent = {4, 2};
    outer.assets.emplace_back(std::move(copied.asset));
    outer.layers.emplace_back(StaticBitmapLayer{{"linked", "Linked"}, StaticSource{"embedded"}});
    return outer;
}
} // namespace

int main() try {
    const auto document = document_fixture();
    const auto* source = std::get_if<RasterAsset>(&document.assets.front());
    const auto original = source->pixels.pixels;
    RasterMask selection{{4, 2}, {0, 255, 255, 0, 0, 255, 255, 0}};
    const auto original_selection = selection.alpha;
    const auto selected = capture_pattern({document, &selection, nullptr, 0, 8, 64});
    check(selected && selected->region.origin.x == 1 && selected->region.origin.y == 0 &&
              selected->tile.width == 2 && selected->tile.height == 2 &&
              selected->tile.pixels == std::vector<std::uint32_t>{0xffff0000U, 0xff00ff00U,
                                                                   0xffffffffU, 0xff000000U},
          "The selected rectangular area did not preserve its colored tile");
    const auto whole = capture_pattern({document, nullptr, nullptr, 0, 8, 64});
    check(whole && whole->tile.width == 4 && whole->tile.height == 2 &&
              whole->tile.pixels == original,
          "A missing selection did not capture the complete finite canvas");
    const CanvasRegion active{{1, 0}, {2, 2}};
    const auto board = capture_pattern({document, nullptr, nullptr, 0, 8, 64, active});
    check(board && board->region == active && board->tile.pixels == selected->tile.pixels,
          "A missing selection did not capture the supplied active canvas");
    check(!capture_pattern({document, nullptr, nullptr, 0, 8, 64, CanvasRegion{{3, 0}, {2, 2}}}) &&
          !capture_pattern({document, &selection, nullptr, 0, 8, 64, active}),
          "An out-of-bounds canvas or an ambiguous selection was accepted");
    check(source->pixels.pixels == original && selection.alpha == original_selection,
          "Capture mutated the source document or selection");
    auto feathered = selection;
    feathered.alpha[1] = 128;
    check(!capture_pattern({document, &feathered, nullptr, 0, 8, 64}),
          "A feathered pattern selection was accepted");
    auto irregular = selection;
    irregular.alpha[5] = 0;
    check(!capture_pattern({document, &irregular, nullptr, 0, 8, 64}),
          "A nonrectangular pattern selection was accepted");
    RasterMask empty{{4, 2}, std::vector<std::uint8_t>(8)};
    check(!capture_pattern({document, &empty, nullptr, 0, 8, 64}),
          "An empty selection was accepted");
    check(!capture_pattern({document, &selection, nullptr, 1, 8, 64}),
          "An out-of-range frame was accepted");
    check(!capture_pattern({document, &selection, nullptr, 0, 1, 64}) &&
              !capture_pattern({document, &selection, nullptr, 0, 8, 3}),
          "The supplied dimension or sample limit was ignored");
    auto embedded = embedded_fixture(document_fixture());
    check(bool(capture_pattern({embedded, nullptr, nullptr, 0, 8, 64})),
          "An embedded canvas within the budget could not be captured");
    embedded.layers.emplace_back(StaticBitmapLayer{{"linked-2", "Linked again"}, StaticSource{"embedded"}});
    check(!capture_pattern({embedded, nullptr, nullptr, 0, 8, 8}),
          "Repeated embedded renders escaped the aggregate capture budget");
    auto nested = document_fixture();
    for (int depth = 0; depth < 9; ++depth) nested = embedded_fixture(std::move(nested));
    check(!capture_pattern({nested, nullptr, nullptr, 0, 8, 1024}),
          "An excessively nested embedded canvas was rendered");
    std::cout << "PATTERN_CAPTURE_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

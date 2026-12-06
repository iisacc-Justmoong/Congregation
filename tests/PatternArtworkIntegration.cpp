#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent = {4, 3}; doc.timeline.frameCount = 2;
    doc.assets.emplace_back(RasterAsset{"blank", makeRasterLayer(4, 3, 0)});
    doc.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"blank"}});
    return doc;
}
std::vector<std::uint32_t> render(const Document& doc, FrameIndex frame) {
    auto result = renderFrameRegion(doc, frame, {{0, 0}, {4, 3}}, {4, 3}, RasterSampling::Nearest);
    check(result.ok(), "cannot inspect the pattern result");
    return result.pixels.pixels;
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated pattern artwork resources");
    Artwork art(directory.path());
    check(art.replace(fixture()), "cannot open the pattern fixture");
    auto tile = makeRasterLayer(2, 2, 0);
    tile.pixels = {0xffff0000U, 0xff00ff00U, 0xff0000ffU, 0xffffffffU};
    const auto before = art.snapshot();
    check(art.apply_pattern(tile, 0, 64), "cannot apply a saved pattern");
    const auto expected = std::vector<std::uint32_t>{0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U,
                                                      0xff0000ffU, 0xffffffffU, 0xff0000ffU, 0xffffffffU,
                                                      0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U};
    check(render(art.document(), 0) == expected && render(art.document(), 1) == std::vector<std::uint32_t>(12, 0),
          "pattern pixels or frame isolation are incorrect");
    const auto after = art.snapshot();
    if (!art.undo()) throw std::runtime_error("pattern undo failed: " + art.error());
    check(art.snapshot() == before, "pattern undo did not restore the document snapshot");
    check(art.can_redo(), "pattern undo did not retain redo history");
    const auto revision = art.revision();
    auto bad = tile; bad.pixels.pop_back();
    check(!art.apply_pattern(bad, 0, 64) && !art.apply_pattern(tile, 2, 64) &&
              !art.apply_pattern(tile, 0, 3) && art.revision() == revision && art.snapshot() == before && art.can_redo(),
          "invalid pattern input changed the document or redo history");
    check(art.redo() && art.snapshot() == after, "pattern insertion could not be redone");
    check(art.undo() && art.apply_selection_mask(RasterMask{{4, 3}, {0, 128, 255, 0, 0, 255, 255, 0, 0, 0, 0, 0}}),
          "cannot prepare a partial pattern selection");
    const auto selection = art.selection_mask_handle();
    check(art.apply_pattern(tile, 0, 64) && art.selection_mask_handle() == selection,
          "pattern application changed the selection");
    const auto selected = render(art.document(), 0);
    check(selected[0] == 0 && selected[1] == 0x8000ff00U && selected[2] == 0xffff0000U &&
              selected[5] == 0xffffffffU && selected[6] == 0xff0000ffU && selected[11] == 0,
          "pattern application ignored selected coverage or alignment");
    // A document can contain multiple canvases. With no selection, the
    // current layer's canvas, including its own origin, defines the fill.
    Artwork multiple(directory.path());
    CanvasDefinition first; first.width = first.pixel_width = 4; first.height = first.pixel_height = 3;
    first.background = "Transparent"; first.name = "First";
    CanvasDefinition second; second.width = second.pixel_width = 2; second.height = second.pixel_height = 2;
    second.background = "Transparent"; second.name = "Second";
    check(multiple.create(first) && multiple.add_canvas(second), "cannot prepare two canvases");
    const auto board = multiple.active_canvas_region();
    check(board.extent == CanvasExtent{2, 2} && board.origin.x > 4, "second canvas is not active");
    check(multiple.apply_pattern(tile, 0, 4096), "cannot fill the active canvas with a pattern");
    const auto* source = staticLayerSource(multiple.document().layers.back());
    const auto* inserted = source ? findRasterAsset(multiple.document(), source->assetId) : nullptr;
    check(inserted && inserted->pixels.width == board.extent.width && inserted->pixels.height == board.extent.height,
          "pattern application allocated pixels outside the active canvas");
    const auto board_pixels = renderFrameRegion(multiple.document(), 0, board, board.extent, RasterSampling::Nearest);
    const auto first_pixels = renderFrameRegion(multiple.document(), 0, {{0, 0}, {4, 3}}, {4, 3}, RasterSampling::Nearest);
    check(board_pixels.ok() && board_pixels.pixels.pixels == tile.pixels && first_pixels.ok() &&
              first_pixels.pixels.pixels == std::vector<std::uint32_t>(12, 0),
          "pattern application did not remain within the active canvas");
    const auto extent = multiple.document().extent;
    RasterMask across{extent, std::vector<std::uint8_t>(std::size_t(extent.width) * std::size_t(extent.height))};
    across.alpha[0] = 255; across.alpha[std::size_t(board.origin.x)] = 255;
    check(multiple.apply_selection_mask(across), "cannot prepare a selection spanning two canvases");
    const auto cross_snapshot = multiple.snapshot();
    const auto cross_revision = multiple.revision();
    check(!multiple.apply_pattern(tile, 0, 4096) && multiple.snapshot() == cross_snapshot &&
              multiple.revision() == cross_revision,
          "a selection spanning canvases changed the document");
    std::cout << "PATTERN_ARTWORK_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

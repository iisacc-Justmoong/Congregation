#include <Canvas/Artwork.h>
#include <Canvas/CustomShapeCapture.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <variant>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document; document.extent = {6, 5}; document.timeline.frameCount = 2;
    document.assets.emplace_back(RasterAsset{"blank", makeRasterLayer(6, 5, 0)});
    document.layers.emplace_back(StaticBitmapLayer{{"background", "Background"}, StaticSource{"blank"}});
    return document;
}
CapturedCustomShape shape() {
    VectorPath path;
    path.commands = {MoveTo{{0, 0}}, iiSharedCanvas::LineTo{{2, 0}}, iiSharedCanvas::LineTo{{2, 2}}, iiSharedCanvas::LineTo{{0, 2}}, ClosePath{}};
    path.fill = SolidPaint{0xff001122};
    AffineTransform transform; transform.translationX = 40; transform.translationY = 50;
    return {VectorAsset{"source", {2, 2}, {std::move(path)}}, transform};
}
} // namespace
int main(int argc, char** argv) {
    require(argc == 2, "A resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    require(directory.isValid(), "Cannot allocate isolated artwork resources");
    Artwork art(directory.path());
    require(art.replace(fixture()), "Cannot open the artwork fixture");
    const auto before = art.snapshot();
    const auto original_shape = shape();
    require(art.insert_custom_shape(original_shape, {2, 1}, 0xffe02040, 0), "Cannot insert the saved shape");
    require(original_shape.asset.id == "source" && original_shape.transform.translationX == 40,
            "Insertion modified the caller-owned preset");
    const auto* selected = findStaticVectorLayer(art.document(), art.selected());
    const auto* asset = selected ? findVectorAsset(art.document(), selected->content.assetId) : nullptr;
    require(asset && asset->paths.size() == 1 && asset->paths[0].fill &&
            asset->paths[0].fill->argb == 0xffe02040 && selected->properties.transform.translationX == 2 &&
            selected->properties.transform.translationY == 1,
            "Insertion lost the geometry, target origin, or foreground color");
    auto frame0 = renderFrameRegion(art.document(), 0, {{0, 0}, {6, 5}}, {6, 5}, RasterSampling::Nearest);
    auto frame1 = renderFrameRegion(art.document(), 1, {{0, 0}, {6, 5}}, {6, 5}, RasterSampling::Nearest);
    require(frame0.ok() && frame0.pixels.pixels[1 * 6 + 2] == 0xffe02040 &&
            frame0.pixels.pixels[0] == 0 && frame1.ok() && frame1.pixels.pixels[1 * 6 + 2] == 0,
            "The inserted vector did not render in the requested location and frame");
    const auto after = art.snapshot();
    require(art.undo() && art.snapshot() == before && art.can_redo(), "Shape undo did not restore the document");
    const auto revision = art.revision();
    auto invalid = original_shape; invalid.asset.paths[0].commands.pop_back();
    require(!art.insert_custom_shape(invalid, {2, 1}, 0xffe02040, 0) &&
            !art.insert_custom_shape(original_shape, {2, 1}, 0xffe02040, 2) &&
            !art.insert_custom_shape(original_shape, {std::numeric_limits<double>::quiet_NaN(), 1}, 0xffe02040, 0) &&
            art.snapshot() == before && art.revision() == revision && art.can_redo(),
            "Invalid insertion changed the document or redo history");
    require(art.redo() && art.snapshot() == after, "The inserted shape could not be redone");
    require(art.undo(), "Cannot prepare a selected shape insertion");
    RasterMask selected_mask{{6, 5}, std::vector<std::uint8_t>(30, 0)};
    selected_mask.alpha[1 * 6 + 2] = 128;
    selected_mask.alpha[1 * 6 + 3] = 255;
    require(art.apply_selection_mask(std::move(selected_mask)), "Cannot prepare a partial selection");
    const auto selection = art.selection_mask_handle();
    require(art.insert_custom_shape(original_shape, {2, 1}, 0xffe02040, 0) &&
            art.selection_mask_handle() == selection,
            "A saved shape did not respect and preserve the current selection");
    const auto masked = renderFrameRegion(art.document(), 0, {{0, 0}, {6, 5}}, {6, 5}, RasterSampling::Nearest);
    require(masked.ok() && masked.pixels.pixels[1 * 6 + 2] == 0x80e02040 &&
            masked.pixels.pixels[1 * 6 + 3] == 0xffe02040 && masked.pixels.pixels[2 * 6 + 2] == 0,
            "A saved shape did not preserve selected coverage");

    // Rotated paths must transform the mask back to document space instead of
    // accidentally rotating the user's existing selection with the shape.
    Artwork rotated(directory.path());
    require(rotated.replace(fixture()), "Cannot prepare rotated shape artwork");
    RasterMask rotated_mask{{6, 5}, std::vector<std::uint8_t>(30, 0)};
    rotated_mask.alpha[1 * 6 + 2] = 255;
    rotated_mask.alpha[1 * 6 + 3] = 128;
    require(rotated.apply_selection_mask(std::move(rotated_mask)), "Cannot prepare a rotated shape selection");
    auto rotated_shape = shape();
    rotated_shape.transform.m11 = 0; rotated_shape.transform.m12 = 1;
    rotated_shape.transform.m21 = -1; rotated_shape.transform.m22 = 0;
    require(rotated.insert_custom_shape(rotated_shape, {4, 1}, 0xffe02040, 0), "Cannot insert a rotated saved shape");
    const auto rotated_pixels = renderFrameRegion(rotated.document(), 0, {{0, 0}, {6, 5}}, {6, 5}, RasterSampling::Nearest);
    require(rotated_pixels.ok() && rotated_pixels.pixels.pixels[1 * 6 + 2] == 0xffe02040 &&
            rotated_pixels.pixels.pixels[1 * 6 + 3] == 0x80e02040 && rotated_pixels.pixels.pixels[2 * 6 + 2] == 0,
            "A rotated saved shape changed the selection's document coordinates");

    auto board_document = fixture();
    Artboard board;
    board.id = "board"; board.name = "Board"; board.region = {{2, 0}, {4, 4}};
    AffineTransform board_transform;
    board_transform.m11 = 0; board_transform.m12 = 1; board_transform.m21 = -1;
    board_transform.m22 = 0; board_transform.translationX = 6;
    board.geometry = ArtboardGeometry{{4, 4}, board_transform};
    board_document.artboards.push_back(board);
    std::get<StaticBitmapLayer>(board_document.layers[0]).properties.artboardId = "board";
    Artwork on_board(directory.path());
    require(on_board.replace(std::move(board_document)) &&
            on_board.insert_custom_shape(original_shape, {3, 1}, 0xffe02040, 0),
            "Cannot insert a saved shape on a rotated artboard");
    const auto* board_layer = findLayer(on_board.document(), on_board.selected());
    require(board_layer && layerProperties(*board_layer).artboardId == std::optional<std::string>{"board"},
            "The inserted shape lost its active artboard");
    const auto board_sample = sampleLayerAt(on_board.document(), *board_layer, 0).transform;
    require(board_sample.m11 == 1 && board_sample.m12 == 0 && board_sample.m21 == 0 && board_sample.m22 == 1 &&
            board_sample.translationX == 3 && board_sample.translationY == 1,
            "A rotated artboard changed the requested document-space shape placement");

    // A small sparse selection on a large canvas must produce a small mask,
    // not materialize the entire 81-million-pixel document.
    Document large; large.extent = {9000, 9000};
    large.assets.emplace_back(ChunkedRasterAsset{"blank", {}});
    large.layers.emplace_back(StaticBitmapLayer{{"background", "Background"}, StaticSource{"blank"}});
    Artwork sparse(directory.path());
    require(sparse.replace(std::move(large)), "Cannot prepare sparse shape artwork");
    const RasterMask coverage{{2, 1}, {128, 255}};
    auto tiled = TiledMask::fromRaster({{0, 0}, {9000, 9000}}, {2, 1}, coverage);
    require(tiled.ok() && sparse.apply_tiled_selection_mask(std::move(tiled.mask)), "Cannot prepare sparse selection");
    const auto sparse_selection = sparse.tiled_selection_handle();
    require(sparse.insert_custom_shape(original_shape, {2, 1}, 0xffe02040, 0) &&
            sparse.tiled_selection_handle() == sparse_selection,
            "A saved shape did not preserve a sparse selection");
    const auto* sparse_layer = findStaticVectorLayer(sparse.document(), sparse.selected());
    const auto* sparse_mask = sparse_layer && sparse_layer->properties.appearance.rasterMask
        ? findRasterAsset(sparse.document(), sparse_layer->properties.appearance.rasterMask->assetId) : nullptr;
    require(sparse_mask && sparse_mask->pixels.width == 2 && sparse_mask->pixels.height == 1,
            "Sparse shape insertion allocated a full-canvas mask");
    const auto sparse_pixels = renderFrameRegion(sparse.document(), 0, {{0, 0}, {6, 5}}, {6, 5}, RasterSampling::Nearest);
    require(sparse_pixels.ok() && sparse_pixels.pixels.pixels[1 * 6 + 2] == 0x80e02040 &&
            sparse_pixels.pixels.pixels[1 * 6 + 3] == 0xffe02040,
            "Sparse selection coverage was not applied to the shape");
}

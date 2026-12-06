#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

// Each fixture owns its document and file; no real user document is opened.
Document dense_document(FrameIndex frames = 1)
{
    Document document;
    document.extent = {4, 3};
    document.timeline = {{24, 1}, frames};
    auto pixels = makeRasterLayer(4, 3, 0);
    pixels.pixels[5] = 0xff123456U;
    pixels.pixels[6] = 0x80abcdefU;
    pixels.pixels[7] = 0xfffedcbaU;
    document.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    return document;
}

std::uint32_t dense_pixel(const Artwork& art, FrameIndex frame, int x, int y)
{
    const auto* item = findLayer(art.document(), "paint");
    const auto* asset = item ? resolveAssetAt(art.document(), *item, frame) : nullptr;
    const auto* raster = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    check(raster != nullptr, "frame does not resolve to a raster asset");
    return raster->pixels.pixels[std::size_t(y) * raster->pixels.width + x];
}

RasterMask partial_selection()
{
    RasterMask result{{4, 3}, std::vector<std::uint8_t>(12, 0)};
    result.alpha[5] = 128;
    result.alpha[6] = 255;
    return result;
}

template<class Plan>
std::uint32_t clipboard_pixel(const Plan& plan, int x, int y)
{
    const int local_x = x - plan.clipboard_origin.x;
    const int local_y = y - plan.clipboard_origin.y;
    check(local_x >= 0 && local_y >= 0 && local_x < plan.clipboard.width &&
          local_y < plan.clipboard.height, "clipboard omitted selected pixels");
    return plan.clipboard.pixels[std::size_t(local_y) * plan.clipboard.width + local_x];
}
}

int main(int argc, char** argv)
try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create isolated test resources");

    // Preparation returns an owned clipboard and never publishes document edits.
    Artwork art(directory.path());
    check(art.replace(dense_document()) && art.apply_selection_mask(partial_selection()),
          "cannot prepare partial selection fixture");
    const auto before = art.snapshot();
    const auto revision = art.revision();
    const auto selected = art.selection_mask_handle();
    auto cut = art.prepare_selected_pixels(0, true);
    check(bool(cut) && art.snapshot() == before && art.revision() == revision &&
          art.selection_mask_handle() == selected, "cut preparation mutated the document");
    check(clipboard_pixel(*cut, 1, 1) == 0x80123456U &&
          clipboard_pixel(*cut, 2, 1) == 0x80abcdefU,
          "clipboard does not contain coverage-scaled active-layer pixels");
    check(art.commit_selected_pixels(std::move(*cut)), "cannot commit cut");
    check(dense_pixel(art, 0, 1, 1) == 0x7f123456U &&
          dense_pixel(art, 0, 2, 1) == 0x00abcdefU &&
          dense_pixel(art, 0, 3, 1) == 0xfffedcbaU && art.selection_mask_handle() == selected,
          "cut did not preserve unselected pixels, hidden RGB and the selection");
    check(art.undo() && art.snapshot() == before && art.selection_mask_handle() == selected,
          "cut undo did not restore exact pixels and selection");
    check(art.redo() && dense_pixel(art, 0, 1, 1) == 0x7f123456U,
          "cut redo did not restore the edit");

    // A selection-only change invalidates a prepared edit even though the file
    // revision did not change. Rejection must preserve the newer selection.
    auto stale = art.prepare_selected_pixels(0, false);
    check(bool(stale) && art.clear_selection(), "cannot prepare stale edit fixture");
    const auto stale_snapshot = art.snapshot();
    const auto stale_revision = art.revision();
    const bool stale_redo = art.can_redo();
    check(!art.commit_selected_pixels(std::move(*stale)) && art.snapshot() == stale_snapshot &&
          art.revision() == stale_revision && !art.has_selection() && art.can_redo() == stale_redo,
          "stale preparation changed the newer session");

    // A shared static asset becomes independent for the active frame.
    Artwork animation(directory.path());
    check(animation.replace(dense_document(2)), "cannot prepare animation fixture");
    auto clear = animation.prepare_selected_pixels(1, false);
    check(bool(clear) && animation.commit_selected_pixels(std::move(*clear)), "cannot clear current frame");
    check(dense_pixel(animation, 0, 1, 1) == 0xff123456U &&
          dense_pixel(animation, 1, 1, 1) == 0x00123456U,
          "clear changed a different frame or failed to clear the current frame");
    check(animation.undo() && dense_pixel(animation, 1, 1, 1) == 0xff123456U &&
          animation.redo() && dense_pixel(animation, 1, 1, 1) == 0x00123456U,
          "frame-local clear is not reversible");

    // Document selection is projected through the current layer transform.
    auto moved_document = dense_document();
    layerProperties(moved_document.layers.front()).transform.translationX = 1;
    Artwork moved(directory.path());
    check(moved.replace(std::move(moved_document)), "cannot prepare transformed fixture");
    RasterMask moved_mask{{4, 3}, std::vector<std::uint8_t>(12, 0)};
    moved_mask.alpha[6] = 255;
    check(moved.apply_selection_mask(std::move(moved_mask)), "cannot select transformed pixel");
    auto moved_cut = moved.prepare_selected_pixels(0, true);
    check(bool(moved_cut) && clipboard_pixel(*moved_cut, 2, 1) == 0xff123456U &&
          moved.commit_selected_pixels(std::move(*moved_cut)) &&
          dense_pixel(moved, 0, 1, 1) == 0x00123456U && dense_pixel(moved, 0, 2, 1) == 0x80abcdefU,
          "transformed selection cut the wrong asset pixel");

    // A small edit in a noisy dense image must retain only touched tile history.
    constexpr std::size_t dense_budget = 128 * 1024;
    Document dense_large;
    dense_large.extent = {256, 256};
    auto dense_pixels = makeRasterLayer(256, 256, 0);
    std::uint32_t random = 0x12345678U;
    for (auto& pixel : dense_pixels.pixels) {
        random ^= random << 13; random ^= random >> 17; random ^= random << 5;
        pixel = 0xff000000U | (random & 0x00ffffffU);
    }
    dense_large.assets.emplace_back(RasterAsset{"pixels", std::move(dense_pixels)});
    dense_large.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    Artwork dense_limited(directory.path(), dense_budget);
    check(dense_limited.replace(std::move(dense_large)) && dense_limited.snapshot().size() > dense_budget &&
          dense_limited.set_selection(SelectionGeometry::Rectangle, {20, 20}, {22, 22},
                                      MaskOperation::Replace, {false, 0}),
          "cannot prepare bounded dense selection fixture");
    const auto dense_before = dense_pixel(dense_limited, 0, 20, 20);
    const auto dense_outside = dense_pixel(dense_limited, 0, 30, 30);
    auto dense_clear = dense_limited.prepare_selected_pixels(0, false);
    check(bool(dense_clear) && dense_limited.commit_selected_pixels(std::move(*dense_clear)) &&
          dense_pixel(dense_limited, 0, 20, 20) == (dense_before & 0x00ffffffU) &&
          dense_pixel(dense_limited, 0, 30, 30) == dense_outside && dense_limited.history_bytes() <= dense_budget,
          "bounded dense clear exceeded history or changed unselected pixels");
    check(dense_limited.undo() && dense_pixel(dense_limited, 0, 20, 20) == dense_before &&
          dense_limited.redo() && dense_pixel(dense_limited, 0, 20, 20) == (dense_before & 0x00ffffffU),
          "bounded dense clear is not reversible");

    // A sparse selection on a large chunked canvas must not materialize the
    // entire canvas. The shared frame is detached as one reversible edit.
    Document sparse_document;
    sparse_document.extent = {9000, 9000};
    sparse_document.timeline = {{24, 1}, 2};
    auto chunk = makeRasterLayer(256, 256, 0);
    chunk.pixels[100 * 256 + 100] = 0xff2468acU;
    chunk.pixels[100 * 256 + 103] = 0xff13579bU;
    sparse_document.assets.emplace_back(ChunkedRasterAsset{"sparse", {{0, 0, std::move(chunk)}}});
    sparse_document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"sparse"}});
    Artwork sparse(directory.path(), 512 * 1024);
    check(sparse.replace(std::move(sparse_document)) &&
          sparse.set_selection(SelectionGeometry::Rectangle, {100, 100}, {102, 102},
                               MaskOperation::Replace, {false, 0}),
          "cannot prepare sparse selection fixture");
    const auto sparse_pixel = [&](FrameIndex frame, int x, int y) {
        const auto* item = findLayer(sparse.document(), "paint");
        const auto* asset = item ? resolveAssetAt(sparse.document(), *item, frame) : nullptr;
        const auto* raster = asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
        check(raster != nullptr, "sparse frame does not resolve to chunks");
        const auto* tile = findRasterChunk(*raster, 0, 0);
        return tile ? tile->pixels.pixels[std::size_t(y) * 256 + x] : 0U;
    };
    auto sparse_cut = sparse.prepare_selected_pixels(1, true);
    check(bool(sparse_cut) && clipboard_pixel(*sparse_cut, 100, 100) == 0xff2468acU &&
          sparse.commit_selected_pixels(std::move(*sparse_cut)), "cannot cut sparse frame selection");
    check(sparse_pixel(0, 100, 100) == 0xff2468acU && sparse_pixel(1, 100, 100) == 0x002468acU &&
          sparse_pixel(1, 103, 100) == 0xff13579bU && sparse.history_bytes() <= 512 * 1024,
          "sparse cut changed another frame, missed a pixel, or exceeded history budget");
    check(sparse.undo() && sparse_pixel(1, 100, 100) == 0xff2468acU &&
          sparse.redo() && sparse_pixel(1, 100, 100) == 0x002468acU,
          "sparse frame cut is not reversible");

    // A write lock after preparation must not publish pixels or consume history.
    Artwork locked(directory.path());
    check(locked.replace(dense_document()) && locked.apply_selection_mask(partial_selection()),
          "cannot prepare locked fixture");
    auto pending = locked.prepare_selected_pixels(0, false);
    check(bool(pending), "cannot prepare edit before lock");
    namespace sql = iiFileProvider::native::sql;
    auto database = sql::Database::open(locked.recovery());
    check(bool(database), "cannot open isolated working file");
    auto transaction = sql::Transaction::begin(*database, true);
    check(bool(transaction), "cannot lock isolated working file");
    const auto locked_snapshot = locked.snapshot();
    const auto locked_revision = locked.revision();
    const bool locked_undo = locked.can_undo(), locked_redo = locked.can_redo();
    check(!locked.commit_selected_pixels(std::move(*pending)) && locked.snapshot() == locked_snapshot &&
          locked.revision() == locked_revision && locked.can_undo() == locked_undo &&
          locked.can_redo() == locked_redo && locked.has_selection(),
          "failed file publication changed document, selection or history");
    check(bool(transaction->rollback()), "cannot release isolated file lock");

    std::cout << "SELECTION_PIXEL_EDIT_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

#include "Artwork.h"
#include <Tool/RasterEditOperations.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Intersect validated canvas regions using widened arithmetic; the result is
// bounded by both inputs and does not retain either borrowed value.
std::optional<CanvasRegion> intersect_regions(CanvasRegion first, CanvasRegion second)
{
    const auto left = std::max<std::int64_t>(first.origin.x, second.origin.x);
    const auto top = std::max<std::int64_t>(first.origin.y, second.origin.y);
    const auto right = std::min(std::int64_t(first.origin.x) + first.extent.width,
                                std::int64_t(second.origin.x) + second.extent.width);
    const auto bottom = std::min(std::int64_t(first.origin.y) + first.extent.height,
                                 std::int64_t(second.origin.y) + second.extent.height);
    if (right <= left || bottom <= top) return {};
    return CanvasRegion{{int(left), int(top)}, {int(right - left), int(bottom - top)}};
}

// Map a bounded world rectangle to a conservative asset-local rectangle.
// Degenerate or unrepresentable transforms are rejected before allocation.
std::optional<CanvasRegion> local_bounds(CanvasRegion world, const AffineTransform& transform)
{
    const double determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!std::isfinite(determinant) || determinant == 0) return {};
    const double left = world.origin.x, top = world.origin.y;
    const double right = left + world.extent.width, bottom = top + world.extent.height;
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {left, bottom}, {right, bottom}}};
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const auto& point : corners) {
        const double x = point.x - transform.translationX, y = point.y - transform.translationY;
        const double local_x = (transform.m22 * x - transform.m21 * y) / determinant;
        const double local_y = (-transform.m12 * x + transform.m11 * y) / determinant;
        if (!std::isfinite(local_x) || !std::isfinite(local_y)) return {};
        x0 = std::min(x0, local_x); y0 = std::min(y0, local_y);
        x1 = std::max(x1, local_x); y1 = std::max(y1, local_y);
    }
    x0 = std::floor(x0); y0 = std::floor(y0); x1 = std::ceil(x1); y1 = std::ceil(y1);
    if (x0 < -1000000000. || y0 < -1000000000. || x1 > 1000000000. || y1 > 1000000000. ||
        x1 <= x0 || y1 <= y0) return {};
    return CanvasRegion{{int(x0), int(y0)}, {int(x1 - x0), int(y1 - y0)}};
}

// Project a changed asset rectangle into the document for clipboard rendering.
std::optional<CanvasRegion> world_bounds(CanvasRegion local, const AffineTransform& transform)
{
    const double left = local.origin.x, top = local.origin.y;
    const double right = left + local.extent.width, bottom = top + local.extent.height;
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {left, bottom}, {right, bottom}}};
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const auto& point : corners) {
        const double x = transform.m11 * point.x + transform.m21 * point.y + transform.translationX;
        const double y = transform.m12 * point.x + transform.m22 * point.y + transform.translationY;
        if (!std::isfinite(x) || !std::isfinite(y)) return {};
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
    x0 = std::floor(x0); y0 = std::floor(y0); x1 = std::ceil(x1); y1 = std::ceil(y1);
    if (x0 < -1000000000. || y0 < -1000000000. || x1 > 1000000000. || y1 > 1000000000. ||
        x1 <= x0 || y1 <= y0) return {};
    return CanvasRegion{{int(x0), int(y0)}, {int(x1 - x0), int(y1 - y0)}};
}

std::optional<CanvasRegion> unite_regions(std::optional<CanvasRegion> current, CanvasRegion next)
{
    if (!current) return next;
    const auto left = std::min<std::int64_t>(current->origin.x, next.origin.x);
    const auto top = std::min<std::int64_t>(current->origin.y, next.origin.y);
    const auto right = std::max(std::int64_t(current->origin.x) + current->extent.width,
                                std::int64_t(next.origin.x) + next.extent.width);
    const auto bottom = std::max(std::int64_t(current->origin.y) + current->extent.height,
                                 std::int64_t(next.origin.y) + next.extent.height);
    if (right - left > std::numeric_limits<int>::max() || bottom - top > std::numeric_limits<int>::max())
        return {};
    return CanvasRegion{{int(left), int(top)}, {int(right - left), int(bottom - top)}};
}
}

// A plan owns its replacement and the identities needed to reject stale work.
// It never owns or invokes the originating Artwork or a system resource.
struct SelectionPixelEditData final {
    struct Patch final {
        CanvasRegion region;
        std::vector<std::uint32_t> pixels;
    };
    std::filesystem::path recovery;
    std::uint64_t revision = 0;
    std::string layer;
    FrameIndex frame = 0;
    std::shared_ptr<const RasterMask> dense_selection;
    std::shared_ptr<const TiledMask> tiled_selection;
    std::string asset;
    std::vector<Patch> patches;
    bool chunked = false;
    bool changed = false;
};

std::optional<SelectionPixelEdit> Artwork::prepare_selected_pixels(FrameIndex frame, bool include_clipboard)
{
    if (!file_.isOpen()) { fail("The working file is unavailable; reopen it to resolve the external change"); return {}; }
    if (stroke_active()) { fail("Finish the current stroke before editing selected pixels"); return {}; }
    if (frame >= draft_.timeline.frameCount) { fail("The current frame is outside the document timeline"); return {}; }
    if (layer_mask_selected()) { fail("Editing selected mask pixels is not available yet"); return {}; }
    const auto* selected = findLayer(draft_, selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                      !std::holds_alternative<DynamicBitmapLayer>(*selected))) {
        fail("Select an editable bitmap layer"); return {};
    }
    const auto sample = sampleLayerAt(draft_, *selected, frame);
    const auto& transform = sample.transform;
    const auto determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!sample.visible || !std::isfinite(determinant) || determinant == 0 ||
        !std::isfinite(transform.translationX) || !std::isfinite(transform.translationY)) {
        fail("The selected layer is hidden or has a degenerate transform"); return {};
    }
    const auto* asset = resolveAssetAt(draft_, *selected, frame);
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* chunks = asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
    if (!bitmap && !chunks) { fail("The current frame has no supported raster bitmap"); return {}; }
    const auto canvas = active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled))) {
        fail("Selection no longer matches the canvas"); return {};
    }
    try {
        auto data = std::make_shared<SelectionPixelEditData>();
        data->recovery = recovery_; data->revision = file_.revision(); data->layer = selected_; data->frame = frame;
        data->dense_selection = selection_mask_handle(); data->tiled_selection = tiled_selection_handle();
        data->asset = bitmap ? bitmap->id : chunks->id;
        const auto coverage = [&](int x, int y) {
            const double wx = transform.m11 * (x + .5) + transform.m21 * (y + .5) + transform.translationX;
            const double wy = transform.m12 * (x + .5) + transform.m22 * (y + .5) + transform.translationY;
            return std::isfinite(wx) && std::isfinite(wy) && wx >= canvas.origin.x && wy >= canvas.origin.y &&
                   wx < double(canvas.origin.x) + canvas.extent.width && wy < double(canvas.origin.y) + canvas.extent.height
                       ? selection_coverage(wx, wy) : std::uint8_t{0};
        };
        auto world = selection_ ? selection_bounds() : std::optional<CanvasRegion>{canvas};
        if (world) world = intersect_regions(*world, canvas);
        const auto local = world ? local_bounds(*world, transform) : std::optional<CanvasRegion>{};
        if (world && !local) { fail("Selection exceeds the asset coordinate range"); return {}; }
        std::uint64_t visited = 0, stored = 0;
        // The engine consumes owned tiles. Keeping each tile bounded avoids a
        // canvas-sized mask and lets the bitmap journal retain only changed tiles.
        const auto append = [&](CanvasRegion region, const auto& read) {
            constexpr int side = BitmapPreviewTileSide;
            const auto right = std::int64_t(region.origin.x) + region.extent.width;
            const auto bottom = std::int64_t(region.origin.y) + region.extent.height;
            for (auto top = std::int64_t(region.origin.y); top < bottom; top += side)
                for (auto left = std::int64_t(region.origin.x); left < right; left += side) {
                    const int width = int(std::min<std::int64_t>(side, right - left));
                    const int height = int(std::min<std::int64_t>(side, bottom - top));
                    const auto count = std::uint64_t(width) * height;
                    visited += count;
                    if (visited > 64ULL * 1024 * 1024) return fail("Selected pixel edit exceeds the working budget");
                    RasterImageData image{{{int(left), int(top)}, width, height},
                                          std::vector<std::uint32_t>(std::size_t(count))};
                    RasterSelectionData mask{image.bounds, std::vector<std::uint8_t>(std::size_t(count))};
                    bool candidate = false;
                    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                        const int ax = int(left) + x, ay = int(top) + y;
                        const auto i = std::size_t(y) * width + x;
                        image.argb[i] = read(ax, ay); mask.alpha[i] = coverage(ax, ay);
                        candidate |= (image.argb[i] >> 24) != 0 && mask.alpha[i] != 0;
                    }
                    if (!candidate) continue;
                    auto patch = SelectionClearPatch{}.execute(image, mask);
                    if (!patch) return fail("Cannot prepare the selected pixel edit");
                    if (patch->after.argb == image.argb) continue;
                    stored += count;
                    if (stored > history_budget_ / 16) return fail("Selected pixel edit exceeds the history budget");
                    data->patches.push_back({{{int(left), int(top)}, {width, height}}, std::move(patch->after.argb)});
                }
            return true;
        };
        if (bitmap) {
            const auto& pixels = bitmap->pixels;
            const auto count = std::uint64_t(pixels.width) * std::uint64_t(pixels.height);
            if (pixels.width <= 0 || pixels.height <= 0 || count != pixels.pixels.size() ||
                count > 64ULL * 1024 * 1024) {
                fail("Selected pixel edit exceeds the working or history budget"); return {};
            }
            const auto part = local ? intersect_regions(*local, {{0, 0}, {pixels.width, pixels.height}})
                                    : std::optional<CanvasRegion>{};
            if (part && !append(*part, [&](int x, int y) { return pixels.pixels[std::size_t(y) * pixels.width + x]; }))
                return {};
        } else {
            data->chunked = true;
            const int side = draft_.infiniteCanvas.chunkSize;
            if (side <= 0 || side > 4096) { fail("Invalid raster chunk size"); return {}; }
            if (local) for (const auto& chunk : chunks->chunks) {
                const auto left = std::int64_t(chunk.column) * side, top = std::int64_t(chunk.row) * side;
                if (left < -1000000000LL || top < -1000000000LL || left + side > 1000000000LL ||
                    top + side > 1000000000LL || chunk.pixels.width != side || chunk.pixels.height != side ||
                    chunk.pixels.pixels.size() != std::size_t(side) * side) {
                    fail("Invalid raster chunk coordinates or pixels"); return {};
                }
                const auto part = intersect_regions(*local, {{int(left), int(top)}, {side, side}});
                if (!part) continue;
                if (!append(*part, [&](int x, int y) {
                    return chunk.pixels.pixels[std::size_t(y - top) * side + std::size_t(x - left)];
                })) return {};
            }
        }
        data->changed = !data->patches.empty();
        SelectionPixelEdit result;
        if (include_clipboard && data->changed) {
            std::optional<CanvasRegion> region;
            for (const auto& patch : data->patches) {
                const auto bounds = world_bounds(patch.region, transform);
                if (!bounds) { fail("Selected pixels exceed the clipboard coordinate range"); return {}; }
                region = unite_regions(region, *bounds);
                if (!region) { fail("Selected clipboard bounds are too large"); return {}; }
            }
            if (region && world) region = intersect_regions(*region, *world);
            if (!region) { fail("Selected pixels are outside the active canvas"); return {}; }
            const auto area = std::uint64_t(region->extent.width) * region->extent.height;
            if (area > 64ULL * 1024 * 1024 || area > history_budget_ / 16) {
                fail("Selected clipboard image exceeds the working budget"); return {};
            }
            const auto found = std::find_if(draft_.layers.begin(), draft_.layers.end(),
                [&](const auto& item) { return layerProperties(item).id == selected_; });
            const auto index = std::size_t(std::distance(draft_.layers.begin(), found));
            auto rendered = renderFrameLayerTiles(draft_, frame, index, {{*region, region->extent}});
            if (!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size() != 1) {
                fail(rendered.message.empty() ? "Cannot render the selected layer" : rendered.message); return {};
            }
            auto& frame_pixels = rendered.tiles.front().pixels;
            RasterImageData clipboard_image{{{region->origin.x, region->origin.y}, region->extent.width, region->extent.height},
                                             std::move(frame_pixels.pixels)};
            RasterSelectionData clipboard_mask{clipboard_image.bounds, std::vector<std::uint8_t>(std::size_t(area), 0)};
            for (int y = 0; y < region->extent.height; ++y) for (int x = 0; x < region->extent.width; ++x)
                clipboard_mask.alpha[std::size_t(y) * region->extent.width + x] =
                    selection_coverage(double(region->origin.x) + x + .5, double(region->origin.y) + y + .5);
            auto cut = SelectionCutPatch{}.execute(clipboard_image, clipboard_mask);
            if (!cut) { fail("Cannot prepare the selected clipboard pixels"); return {}; }
            result.clipboard = makeRasterLayer(region->extent.width, region->extent.height, 0);
            result.clipboard.pixels = std::move(cut->clipboard.argb);
            result.clipboard_origin = region->origin;
        }
        result.prepared_ = std::move(data);
        error_.clear();
        return result;
    } catch (const std::bad_alloc&) { fail("Insufficient memory for selected pixels"); return {}; }
}

bool Artwork::commit_selected_pixels(SelectionPixelEdit plan)
{
    const auto& data = plan.prepared_;
    if (!data || !file_.isOpen() || stroke_active() || data->recovery != recovery_ ||
        data->revision != file_.revision() || data->layer != selected_ || layer_mask_selected() ||
        data->dense_selection != selection_mask_handle() || data->tiled_selection != tiled_selection_handle())
        return fail("The selected pixel edit is no longer current");
    if (!data->changed) { error_.clear(); return true; }
    bool draft_edit_started = false;
    try {
        if (data->chunked) {
            const auto* selected = findLayer(draft_, selected_);
            const auto* asset = selected ? resolveAssetAt(draft_, *selected, data->frame) : nullptr;
            const auto* original = asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
            if (!original || original->id != data->asset) return fail("The selected chunk asset is no longer current");
            const auto range = layerProperties(*selected).frameRange;
            const bool isolated = draft_.timeline.frameCount == 1 ||
                (range && range->firstFrame == data->frame && range->lastFrame == data->frame);
            const bool copy_frame = std::holds_alternative<DynamicBitmapLayer>(*selected) || !isolated ||
                                    assetReferences(draft_, original->id).size() > 1;
            const auto rollback = [&](std::string reason) { restore_draft(); bind(); return fail(std::move(reason)); };
            std::optional<ChunkFrameHistory> frame_history;
            std::string target = original->id;
            draft_edit_started = true;
            raster_.unbind(); chunks_.unbind();
            if (copy_frame) {
                auto content = *original;
                auto before = capture_frame_source(draft_, selected_);
                if (!before) return rollback("The current frame source is unavailable");
                DocumentEditor editor(draft_);
                if (!replace_frame_chunked(editor, data->frame, std::move(content), target)) return rollback(error_);
                auto after = capture_frame_source(draft_, selected_);
                if (!after) return rollback("The copied frame source is unavailable");
                frame_history = ChunkFrameHistory{selected_, data->asset, target, std::move(*before), std::move(*after)};
            }
            if (!chunks_.bind(draft_, target)) return rollback("Cannot bind the selected chunk target");
            std::vector<BitmapPatch> patches; patches.reserve(data->patches.size());
            for (const auto& patch : data->patches)
                patches.push_back({{{patch.region.origin.x, patch.region.origin.y}, patch.region.extent.width,
                                    patch.region.extent.height}, patch.pixels});
            if (!chunks_.replaceAssetPatches(patches)) return rollback(chunks_.lastError());
            return commit_compact_chunk_history(std::make_shared<ChunkedBitmapEditor>(chunks_), selected_,
                                                std::nullopt, std::nullopt, std::move(frame_history), data->frame);
        }
        const auto* selected = findLayer(draft_, selected_);
        const auto* asset = selected ? resolveAssetAt(draft_, *selected, data->frame) : nullptr;
        const auto* original = asset ? std::get_if<RasterAsset>(asset) : nullptr;
        if (!original || original->id != data->asset) return fail("The selected bitmap is no longer current");
        const auto range = layerProperties(*selected).frameRange;
        const bool isolated = draft_.timeline.frameCount == 1 ||
            (range && range->firstFrame == data->frame && range->lastFrame == data->frame);
        const bool copy_frame = std::holds_alternative<DynamicBitmapLayer>(*selected) || !isolated ||
                                assetReferences(draft_, original->id).size() > 1;
        if (!copy_frame) {
            std::vector<BitmapPatch> patches; patches.reserve(data->patches.size());
            std::optional<CanvasRegion> dirty;
            for (const auto& patch : data->patches) {
                patches.push_back({{{patch.region.origin.x, patch.region.origin.y}, patch.region.extent.width,
                                    patch.region.extent.height}, patch.pixels});
                dirty = unite_regions(dirty, patch.region);
                if (!dirty) return fail("Selected pixel bounds are too large");
            }
            auto journal = std::make_shared<BitmapEditor>(draft_, data->asset);
            if (!journal->isBound()) return fail("Cannot bind the selected bitmap");
            draft_edit_started = true;
            if (!journal->replacePatches(patches)) {
                auto reason = journal->lastError(); restore_draft(); bind(); return fail(std::move(reason));
            }
            return commit_raster_pixel_history(std::move(journal), selected_, data->frame, dirty);
        }
        auto pixels = original->pixels;
        for (const auto& patch : data->patches)
            for (int y = 0; y < patch.region.extent.height; ++y)
                std::copy_n(patch.pixels.begin() + std::size_t(y) * patch.region.extent.width,
                            patch.region.extent.width,
                            pixels.pixels.begin() + std::size_t(patch.region.origin.y + y) * pixels.width +
                                patch.region.origin.x);
        return edit([&](DocumentEditor& editor) {
            std::string replacement;
            return replace_frame_bitmap(editor, data->frame, std::move(pixels), replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, data->frame});
    } catch (const std::bad_alloc&) {
        if (draft_edit_started) {
            restore_draft();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        }
        return fail("Insufficient memory for selected pixel history");
    }
}
} // namespace congregation::native

#include "Artwork.h"
#include "CustomShapeCapture.h"
#include <Shared/Data.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// Compute inverse(base) * world. Both transforms are owned values, and a
// singular or nonfinite result cannot be used for layer or mask placement.
[[nodiscard]] std::optional<AffineTransform> relative_transform(
    const AffineTransform& world, const AffineTransform& base) noexcept {
    const auto determinant = base.m11 * base.m22 - base.m12 * base.m21;
    if (!std::isfinite(determinant) || determinant == 0) return {};
    const auto x = world.translationX - base.translationX;
    const auto y = world.translationY - base.translationY;
    AffineTransform result{
        (base.m22 * world.m11 - base.m21 * world.m12) / determinant,
        (-base.m12 * world.m11 + base.m11 * world.m12) / determinant,
        (base.m22 * world.m21 - base.m21 * world.m22) / determinant,
        (-base.m12 * world.m21 + base.m11 * world.m22) / determinant,
        (base.m22 * x - base.m21 * y) / determinant,
        (-base.m12 * x + base.m11 * y) / determinant};
    if (!std::isfinite(result.m11) || !std::isfinite(result.m12) ||
        !std::isfinite(result.m21) || !std::isfinite(result.m22) ||
        !std::isfinite(result.translationX) || !std::isfinite(result.translationY)) return {};
    return result;
}

[[nodiscard]] std::optional<AffineTransform> relative_to_board(
    const AffineTransform& world, const Artboard& board) noexcept {
    AffineTransform base;
    if (board.geometry) base = board.geometry->transform;
    else { base.translationX = board.region.origin.x; base.translationY = board.region.origin.y; }
    return relative_transform(world, base);
}

// Intersect integer canvas regions without overflowing either endpoint.
[[nodiscard]] std::optional<CanvasRegion> intersection(CanvasRegion a, CanvasRegion b) noexcept {
    const auto left = std::max<std::int64_t>(a.origin.x, b.origin.x);
    const auto top = std::max<std::int64_t>(a.origin.y, b.origin.y);
    const auto right = std::min(std::int64_t(a.origin.x) + a.extent.width,
                                std::int64_t(b.origin.x) + b.extent.width);
    const auto bottom = std::min(std::int64_t(a.origin.y) + a.extent.height,
                                 std::int64_t(b.origin.y) + b.extent.height);
    if (right <= left || bottom <= top) return {};
    return CanvasRegion{{static_cast<int>(left), static_cast<int>(top)},
                        {static_cast<int>(right - left), static_cast<int>(bottom - top)}};
}

// Preflight the borrowed geometry before making an owned proposal. This bounds
// copying even when the caller bypasses the persistent catalog.
[[nodiscard]] bool bounded(const VectorAsset& asset) noexcept {
    if (asset.id.size() > 4096 || asset.paths.empty() || asset.paths.size() > CustomShapeGeometryLimits::paths)
        return false;
    std::size_t count = 0;
    for (const auto& path : asset.paths) {
        if (path.commands.size() > CustomShapeGeometryLimits::commands - count) return false;
        count += path.commands.size();
    }
    return !asset.shape || asset.shape->nodes.size() <= CustomShapeGeometryLimits::commands - count;
}
} // namespace

bool Artwork::insert_custom_shape(const CapturedCustomShape& shape, Point origin,
                                  std::uint32_t color, FrameIndex frame) {
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    if (stroke_active()) return fail("Finish the current stroke before inserting a shape");
    if (frame >= draft_.timeline.frameCount || !std::isfinite(origin.x) || !std::isfinite(origin.y) || !bounded(shape.asset))
        return fail("The shape frame, origin or geometry budget is invalid");
    try {
        // Reuse the detached capture contract to check all path, Boolean and
        // transform invariants before asking the document editor to mutate.
        Document probe;
        probe.extent = shape.asset.viewport;
        probe.assets.emplace_back(shape.asset);
        StaticVectorLayer source{{"shape-probe", "Shape"}, StaticSource{shape.asset.id}};
        source.properties.transform = shape.transform;
        probe.layers.emplace_back(std::move(source));
        auto captured = capture_custom_shape({probe, "shape-probe", 0,
                                              CustomShapeGeometryLimits::paths, CustomShapeGeometryLimits::commands});
        if (!captured) return fail(captured.error());
        auto transform = captured->transform;
        transform.translationX = origin.x; transform.translationY = origin.y;
        const auto world_transform = transform;
        std::optional<std::string> board_id;
        if (const auto* current = findLayer(draft_, selected_)) {
            const auto& properties = layerProperties(*current);
            if (properties.artboardId) {
                const auto* board = findArtboard(draft_, *properties.artboardId);
                if (!board) return fail("The active canvas is unavailable");
                auto local = relative_to_board(transform, *board);
                if (!local) return fail("The active canvas transform is invalid");
                board_id = board->id; transform = *local;
            }
        }
        auto asset = std::move(captured->asset);
        for (auto& path : asset.paths) { path.fill = SolidPaint{color}; path.stroke.reset(); }
        if (asset.shape) asset.shape->color = color;
        const auto dense = selection_mask_handle();
        const auto tiled = tiled_selection_handle();
        if (dense && tiled) return fail("The selection representation is ambiguous");
        std::optional<RasterLayer> selection_pixels;
        std::optional<AffineTransform> selection_transform;
        if (dense || tiled) {
            const auto document_region = canvasRegion(draft_);
            auto region = intersection(document_region, active_canvas_region());
            if (!region) { error_.clear(); return true; }
            if (tiled) {
                if (tiled->domain() != document_region) return fail("The selection no longer matches the canvas");
                const auto bounds = tiled->nonzeroBounds();
                if (!bounds) { error_.clear(); return true; }
                region = intersection(*region, *bounds);
                if (!region) { error_.clear(); return true; }
            } else if (draft_.canvasMode != CanvasMode::Finite || dense->extent != draft_.extent ||
                       std::uint64_t(dense->extent.width) * std::uint64_t(dense->extent.height) != dense->alpha.size()) {
                return fail("The selection no longer matches the canvas");
            }
            const auto pixels = std::uint64_t(region->extent.width) * std::uint64_t(region->extent.height);
            if (pixels > CustomShapeGeometryLimits::selection_pixels || pixels > history_budget_ / 8)
                return fail("The selected shape exceeds the working or history budget");
            auto mask = makeRasterLayer(region->extent.width, region->extent.height, 0);
            bool any = false;
            if (tiled) {
                auto coverage = tiled->materialize(*region);
                if (!coverage) return fail(coverage.error());
                if (coverage->extent != region->extent || coverage->alpha.size() != mask.pixels.size())
                    return fail("The tiled selection could not be materialized safely");
                for (std::size_t i = 0; i < coverage->alpha.size(); ++i) {
                    const auto alpha = coverage->alpha[i]; any = any || alpha != 0;
                    mask.pixels[i] = (std::uint32_t(alpha) << 24) | 0xffffffU;
                }
            } else {
                const auto offset_x = std::int64_t(region->origin.x) - document_region.origin.x;
                const auto offset_y = std::int64_t(region->origin.y) - document_region.origin.y;
                for (int y = 0; y < region->extent.height; ++y)
                    for (int x = 0; x < region->extent.width; ++x) {
                        const auto source = std::size_t(offset_y + y) * std::size_t(dense->extent.width) + std::size_t(offset_x + x);
                        const auto target = std::size_t(y) * std::size_t(region->extent.width) + std::size_t(x);
                        const auto alpha = dense->alpha[source]; any = any || alpha != 0;
                        mask.pixels[target] = (std::uint32_t(alpha) << 24) | 0xffffffU;
                    }
            }
            if (!any) { error_.clear(); return true; }
            AffineTransform selection_world;
            selection_world.translationX = region->origin.x;
            selection_world.translationY = region->origin.y;
            selection_transform = relative_transform(selection_world, world_transform);
            if (!selection_transform) return fail("The shape selection transform is invalid");
            selection_pixels = std::move(mask);
        }
        const auto asset_id = uuid(), layer_id = uuid(), mask_id = selection_pixels ? uuid() : std::string{};
        const auto expression = std::move(asset.shape);
        return edit([&](DocumentEditor& editor) {
            if (selection_pixels && !editor.insertRasterAsset(mask_id, std::move(*selection_pixels)).ok()) return false;
            if (!editor.insertVectorAsset(asset_id, asset.viewport, std::move(asset.paths)).ok()) return false;
            auto* inserted = findVectorAsset(draft_, asset_id);
            if (!inserted) return false;
            inserted->shape = expression;
            LayerProperties properties{layer_id, "Custom Shape"};
            properties.transform = transform;
            properties.frameRange = LayerFrameRange{frame, frame};
            properties.artboardId = board_id;
            if (selection_pixels) {
                LayerMask mask;
                mask.assetId = mask_id;
                mask.channel = MaskChannel::Alpha;
                mask.linkedToLayer = true;
                mask.outsideCoverage = 0;
                mask.transform = *selection_transform;
                properties.appearance.rasterMask = std::move(mask);
            }
            if (!editor.insertLayer(StaticVectorLayer{std::move(properties), StaticSource{asset_id}}).ok()) return false;
            selected_ = layer_id;
            return true;
        });
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}
} // namespace congregation::native

#include "LayerContentGeometry.h"

#include <Document/TransparentBoundsScanner.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>

namespace congregation::native {
using namespace iiSharedCanvas;
using Bounds = LayerContentBounds;
// Accumulate one affine-transformed, half-open local rectangle. Coordinates
// are bounded to the SDK's finite integer canvas domain before publication.
bool include_world_rectangle(Bounds& bounds, const AffineTransform& transform,
                       double left, double top, double right, double bottom)
{
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {right, bottom}, {left, bottom}}};
    constexpr double coordinate_limit = 2147483647.0;
    for (const auto point : corners) {
        const double x = transform.m11 * point.x + transform.m21 * point.y + transform.translationX;
        const double y = transform.m12 * point.x + transform.m22 * point.y + transform.translationY;
        if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > coordinate_limit || std::abs(y) > coordinate_limit)
            return false;
        if (!bounds.any) bounds = {true, x, y, x, y};
        else {
            bounds.left = std::min(bounds.left, x); bounds.right = std::max(bounds.right, x);
            bounds.top = std::min(bounds.top, y); bounds.bottom = std::max(bounds.bottom, y);
        }
    }
    return true;
}

// Borrowed bitmap storage is never changed. Transparent RGB does not enlarge
// the target bounds, and a shared budget limits work across all layers.
static bool include_raster(Bounds& bounds, const ::RasterLayer& pixels, const AffineTransform& transform,
                    std::int64_t origin_x, std::int64_t origin_y, std::uint64_t& remaining)
{
    if (pixels.width <= 0 || pixels.height <= 0) return false;
    const auto count = std::uint64_t(pixels.width) * std::uint64_t(pixels.height);
    if (count > remaining || pixels.pixels.size() != count) return false;
    remaining -= count;
    // For an axis-aligned transform the SDK's alpha scan gives an exact
    // bounding rectangle, avoiding four affine evaluations for every opaque
    // pixel on the common path. General affine transforms retain the exact
    // per-pixel path below because an enclosing rectangle could overestimate.
    if (transform.m12 == 0 && transform.m21 == 0) {
        const auto scanned = TransparentBoundsScanner{}(pixels, {}, 0, static_cast<std::size_t>(count));
        if (!scanned.ok()) return false;
        if (!scanned.bounds) return true;
        const auto& region = *scanned.bounds;
        const double left = double(origin_x) + region.origin.x;
        const double top = double(origin_y) + region.origin.y;
        return include_world_rectangle(bounds, transform, left, top,
                                       left + region.extent.width, top + region.extent.height);
    }
    for (int y = 0; y < pixels.height; ++y) {
        for (int x = 0; x < pixels.width; ++x) {
            if ((pixels.pixels[std::size_t(y) * pixels.width + x] >> 24) == 0) continue;
            const double px = double(origin_x + x), py = double(origin_y + y);
            if (!include_world_rectangle(bounds, transform, px, py, px + 1, py + 1)) return false;
        }
    }
    return true;
}

// A stock solid canvas rectangle has known bounds. General vector paths,
// strokes and shape expressions require a separate exact bounds implementation.
static bool include_vector(Bounds& bounds, const VectorAsset& vector, const AffineTransform& transform)
{
    if (!vector.shape && vector.paths.empty()) return true;
    if (vector.shape || vector.paths.size() != 1 || vector.viewport.width <= 0 || vector.viewport.height <= 0)
        return false;
    const auto& path = vector.paths.front();
    if (!path.fill || path.stroke || path.commands.size() != 5) return false;
    const auto* a = std::get_if<MoveTo>(&path.commands[0]);
    const auto* b = std::get_if<LineTo>(&path.commands[1]);
    const auto* c = std::get_if<LineTo>(&path.commands[2]);
    const auto* d = std::get_if<LineTo>(&path.commands[3]);
    if (!a || !b || !c || !d || !std::holds_alternative<ClosePath>(path.commands[4]) ||
        a->point != Point{0, 0} || b->point != Point{double(vector.viewport.width), 0} ||
        c->point != Point{double(vector.viewport.width), double(vector.viewport.height)} ||
        d->point != Point{0, double(vector.viewport.height)}) return false;
    return (path.fill->argb >> 24) == 0 ||
        include_world_rectangle(bounds, transform, 0, 0, vector.viewport.width, vector.viewport.height);
}

// Validate an affine before use; singular or nonfinite coordinates cannot
// preserve image contents under an inverse raster sampling operation.
bool valid_layer_affine(const AffineTransform& t) noexcept
{
    const auto determinant = t.m11 * t.m22 - t.m12 * t.m21;
    return std::isfinite(t.m11) && std::isfinite(t.m12) && std::isfinite(t.m21) &&
        std::isfinite(t.m22) && std::isfinite(t.translationX) && std::isfinite(t.translationY) &&
        std::isfinite(determinant) && determinant != 0;
}

std::expected<LayerContentBounds, std::string>
measure_layer_content(const Document& document, const Layer& layer, FrameIndex frame,
                      std::uint64_t& remaining)
{
    if (layerRole(layer) != LayerRole::Artwork)
        return std::unexpected("A selected artwork layer no longer exists");
    if (!std::holds_alternative<StaticBitmapLayer>(layer) && !std::holds_alternative<StaticVectorLayer>(layer))
        return std::unexpected("Content bounds currently require a static bitmap or simple background");
    const auto& properties = layerProperties(layer);
    if (properties.artboardId || !properties.motion.empty())
        return std::unexpected("Content bounds cannot yet resolve artboards or motion keyframes");
    if (std::ranges::any_of(properties.appearance.filters, [](const auto& filter) { return filter.enabled; }) ||
        std::ranges::any_of(properties.appearance.styles.effects, [](const auto& effect) { return effect.enabled; }))
        return std::unexpected("Content bounds cannot yet determine layer-effect bounds");
    if (!valid_layer_affine(properties.transform)) return std::unexpected("The layer transform is invalid");
    const auto* asset = resolveAssetAt(document, layer, frame);
    if (!asset) return std::unexpected("The selected layer has no content at this frame");
    LayerContentBounds bounds;
    bool valid = false;
    if (const auto* raster = std::get_if<RasterAsset>(asset)) {
        valid = include_raster(bounds, raster->pixels, properties.transform, 0, 0, remaining);
    } else if (const auto* tiled = std::get_if<ChunkedRasterAsset>(asset)) {
        const auto size = document.infiniteCanvas.chunkSize;
        if (size > 0 && size <= 4096 && tiled->chunks.size() <= 65536) {
            valid = true;
            for (const auto& chunk : tiled->chunks) {
                if (chunk.pixels.width != size || chunk.pixels.height != size ||
                    !include_raster(bounds, chunk.pixels, properties.transform,
                                    std::int64_t(chunk.column) * size,
                                    std::int64_t(chunk.row) * size, remaining)) {
                    valid = false; break;
                }
            }
        }
    } else if (const auto* vector = std::get_if<VectorAsset>(asset)) {
        valid = include_vector(bounds, *vector, properties.transform);
    }
    if (!valid) return std::unexpected("Cannot determine content bounds or exceeds its work budget");
    return bounds;
}
} // namespace congregation::native

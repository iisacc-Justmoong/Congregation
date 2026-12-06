#include "LayerFixedTransform.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;
std::expected<FixedLayerTransformPlan, std::string>
plan_fixed_layer_transform(const Document& document, std::span<const std::string> selected,
                           FrameIndex frame, FixedLayerTransform operation, std::uint64_t remaining)
{
    if (selected.empty()) return std::unexpected("Select at least one layer to transform");
    if (frame >= document.timeline.frameCount) return std::unexpected("The frame is out of range");
    double a = 0, b = 0, c = 0, d = 0;
    switch (operation) {
    case FixedLayerTransform::rotate_180: a = -1; d = -1; break;
    case FixedLayerTransform::rotate_clockwise: b = -1; c = 1; break;
    case FixedLayerTransform::rotate_counterclockwise: b = 1; c = -1; break;
    case FixedLayerTransform::flip_horizontal: a = -1; d = 1; break;
    case FixedLayerTransform::flip_vertical: a = 1; d = -1; break;
    default: return std::unexpected("Unknown layer transform");
    }
    try {
        LayerContentBounds bounds;
        std::unordered_set<std::string> seen;
        FixedLayerTransformPlan plan;
        plan.changes.reserve(selected.size());
        for (const auto& id : selected) {
            if (!seen.insert(id).second) return std::unexpected("The layer selection contains duplicates");
            const auto* layer = findLayer(document, id);
            if (!layer) return std::unexpected("A selected artwork layer no longer exists");
            const auto measured = measure_layer_content(document, *layer, frame, remaining);
            if (!measured) return std::unexpected(measured.error());
            if (measured->any) {
                if (!bounds.any) bounds = *measured;
                else {
                    bounds.left = std::min(bounds.left, measured->left);
                    bounds.right = std::max(bounds.right, measured->right);
                    bounds.top = std::min(bounds.top, measured->top);
                    bounds.bottom = std::max(bounds.bottom, measured->bottom);
                }
            }
            plan.changes.push_back({id, layerProperties(*layer).transform});
        }
        if (!bounds.any) return std::unexpected("The selected layers contain no visible pixels");
        const double center_x = bounds.left + (bounds.right - bounds.left) / 2;
        const double center_y = bounds.top + (bounds.bottom - bounds.top) / 2;
        // Quarter turns and reflections map the occupied world-space AABB to
        // another exact AABB. Check its complete result before editing even
        // though the input bounds themselves were representable.
        AffineTransform world;
        world.m11 = a; world.m21 = b; world.m12 = c; world.m22 = d;
        world.translationX = center_x - a * center_x - b * center_y;
        world.translationY = center_y - c * center_x - d * center_y;
        LayerContentBounds transformed;
        if (!include_world_rectangle(transformed, world, bounds.left, bounds.top, bounds.right, bounds.bottom))
            return std::unexpected("The transformed content exceeds the supported coordinate range");
        for (auto& change : plan.changes) {
            const auto old = change.transform;
            auto& t = change.transform;
            t.m11 = a * old.m11 + b * old.m12; t.m21 = a * old.m21 + b * old.m22;
            t.m12 = c * old.m11 + d * old.m12; t.m22 = c * old.m21 + d * old.m22;
            t.translationX = center_x + a * (old.translationX - center_x) + b * (old.translationY - center_y);
            t.translationY = center_y + c * (old.translationX - center_x) + d * (old.translationY - center_y);
            if (!valid_layer_affine(t)) return std::unexpected("The resulting layer transform is invalid");
        }
        return plan;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the layer transform");
    }
}
} // namespace congregation::native

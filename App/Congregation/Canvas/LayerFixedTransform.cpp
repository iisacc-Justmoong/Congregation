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
            // A union of several independently painted paths can have a
            // different visible center from the conservative control hull
            // (for example because paths overlap or cancel). Refuse that
            // ambiguous pivot before publishing any of the selected edits.
            const auto* asset=resolveAssetAt(document,*layer,frame);
            const auto* vector=asset ? std::get_if<VectorAsset>(asset) : nullptr;
            if (vector && !vector->shape && vector->paths.size()>1)
                return std::unexpected("Cannot determine an exact pivot for multiple vector paths");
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
        plan.world=world;
        LayerContentBounds transformed;
        if (!include_world_rectangle(transformed, world, bounds.left, bounds.top, bounds.right, bounds.bottom))
            return std::unexpected("The transformed content exceeds the supported coordinate range");
        const auto compose=[](const AffineTransform& a,const AffineTransform& b) {
            return AffineTransform{a.m11*b.m11+a.m21*b.m12,a.m12*b.m11+a.m22*b.m12,
                a.m11*b.m21+a.m21*b.m22,a.m12*b.m21+a.m22*b.m22,
                a.m11*b.translationX+a.m21*b.translationY+a.translationX,
                a.m12*b.translationX+a.m22*b.translationY+a.translationY};
        };
        for (auto& change : plan.changes) {
            auto localWorld=world;
            const auto* layer=findLayer(document,change.layer);
            const auto& boardId=layerProperties(*layer).artboardId;
            if (boardId) {
                const auto* board=findArtboard(document,*boardId);
                if (!board) return std::unexpected("The layer's artboard is unavailable");
                AffineTransform boardTransform;
                if (board->geometry) boardTransform=board->geometry->transform;
                else {boardTransform.translationX=board->region.origin.x;boardTransform.translationY=board->region.origin.y;}
                const auto det=boardTransform.m11*boardTransform.m22-boardTransform.m12*boardTransform.m21;
                if (!std::isfinite(det) || det==0) return std::unexpected("The artboard transform is invalid");
                AffineTransform inverse{boardTransform.m22/det,-boardTransform.m12/det,
                    -boardTransform.m21/det,boardTransform.m11/det,0,0};
                inverse.translationX=-(inverse.m11*boardTransform.translationX+inverse.m21*boardTransform.translationY);
                inverse.translationY=-(inverse.m12*boardTransform.translationX+inverse.m22*boardTransform.translationY);
                localWorld=compose(compose(inverse,world),boardTransform);
            }
            change.transform=compose(localWorld,change.transform);
            if (!valid_layer_affine(change.transform)) return std::unexpected("The resulting layer transform is invalid");
        }
        return plan;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the layer transform");
    }
}
} // namespace congregation::native

#include "LayerAlignment.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;

std::expected<std::vector<LayerOffset>, std::string>
plan_layer_layout(const Document& document, std::span<const std::string> selected,
                  FrameIndex frame, std::optional<CanvasRegion> reference,
                  LayerLayoutCommand command, std::uint64_t remaining)
{
    if (selected.empty() || frame >= document.timeline.frameCount)
        return std::unexpected("Select a layer at a valid frame");
    std::optional<LayerAlignment> alignment;
    std::optional<LayerAxis> axis;
    LayerDistribution distribution = LayerDistribution::Centers;
    enum class Edge { none, start, end } edge = Edge::none;
    switch (command) {
    case LayerLayoutCommand::align_top: alignment = LayerAlignment::Top; break;
    case LayerLayoutCommand::align_vertical_centers: alignment = LayerAlignment::Middle; break;
    case LayerLayoutCommand::align_bottom: alignment = LayerAlignment::Bottom; break;
    case LayerLayoutCommand::align_left: alignment = LayerAlignment::Left; break;
    case LayerLayoutCommand::align_horizontal_centers: alignment = LayerAlignment::Center; break;
    case LayerLayoutCommand::align_right: alignment = LayerAlignment::Right; break;
    case LayerLayoutCommand::distribute_top: axis = LayerAxis::Vertical; edge = Edge::start; break;
    case LayerLayoutCommand::distribute_vertical_centers: axis = LayerAxis::Vertical; break;
    case LayerLayoutCommand::distribute_bottom: axis = LayerAxis::Vertical; edge = Edge::end; break;
    case LayerLayoutCommand::distribute_left: axis = LayerAxis::Horizontal; edge = Edge::start; break;
    case LayerLayoutCommand::distribute_horizontal_centers: axis = LayerAxis::Horizontal; break;
    case LayerLayoutCommand::distribute_right: axis = LayerAxis::Horizontal; edge = Edge::end; break;
    case LayerLayoutCommand::distribute_horizontal_gaps:
        axis = LayerAxis::Horizontal; distribution = LayerDistribution::Gaps; break;
    case LayerLayoutCommand::distribute_vertical_gaps:
        axis = LayerAxis::Vertical; distribution = LayerDistribution::Gaps; break;
    default: return std::unexpected("Unknown layer layout command");
    }
    if (selected.size() < 2 && (!alignment || !reference))
        return std::unexpected("Select at least two layers or a selection boundary");
    if (reference && (reference->extent.width <= 0 || reference->extent.height <= 0))
        return std::unexpected("The selection boundary is empty");
    try {
        std::unordered_set<std::string_view> seen;
        std::unordered_map<std::string_view, const Layer*> available;
        available.reserve(document.layers.size());
        for (const auto& layer : document.layers)
            available.emplace(layerProperties(layer).id, &layer);
        std::vector<LayerGeometry> geometry;
        geometry.reserve(selected.size());
        LayerContentBounds combined;
        for (const auto& id : selected) {
            if (id.empty() || !seen.insert(id).second)
                return std::unexpected("Layer selection contains duplicate or empty IDs");
            const auto found = available.find(id);
            if (found == available.end()) return std::unexpected("A selected layer no longer exists");
            const auto measured = measure_layer_content(document, *found->second, frame, remaining);
            if (!measured) return std::unexpected(measured.error());
            if (!measured->any) return std::unexpected("A selected layer has no visible content");
            const auto& b = *measured;
            geometry.push_back({id, {b.left, b.top, b.right - b.left, b.bottom - b.top}});
            if (!combined.any) combined = b;
            else {
                combined.left = std::min(combined.left, b.left);
                combined.top = std::min(combined.top, b.top);
                combined.right = std::max(combined.right, b.right);
                combined.bottom = std::max(combined.bottom, b.bottom);
            }
        }
        LayerLayoutResult layout;
        if (alignment) {
            const LayerBounds bounds = reference
                ? LayerBounds{double(reference->origin.x), double(reference->origin.y),
                              double(reference->extent.width), double(reference->extent.height)}
                : LayerBounds{combined.left, combined.top, combined.right - combined.left,
                              combined.bottom - combined.top};
            layout = LayerAlignmentSolver{}(geometry, bounds, *alignment);
        } else {
            // The SDK distributes centers or empty gaps. A zero-size proxy
            // converts an edge into the same center-spacing contract.
            auto anchors = geometry;
            if (edge != Edge::none) for (auto& item : anchors) {
                auto& b = item.bounds;
                if (*axis == LayerAxis::Horizontal) {
                    if (edge == Edge::end) b.x += b.width;
                    b.width = 0;
                } else {
                    if (edge == Edge::end) b.y += b.height;
                    b.height = 0;
                }
            }
            layout = LayerDistributionSolver{}(anchors, *axis, distribution);
        }
        if (!layout.ok()) return std::unexpected(layout.error);
        constexpr double limit = 2147483647.0;
        for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
            const auto& b = geometry[i].bounds;
            const auto& offset = layout.offsets[i];
            if (!std::isfinite(offset.x) || !std::isfinite(offset.y) ||
                std::abs(b.x + offset.x) > limit || std::abs(b.x + b.width + offset.x) > limit ||
                std::abs(b.y + offset.y) > limit || std::abs(b.y + b.height + offset.y) > limit)
                return std::unexpected("The resulting content exceeds the supported coordinate range");
        }
        return std::move(layout.offsets);
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan layer layout");
    }
}
} // namespace congregation::native

#include "SnapLayerTargets.h"
#include "LayerContentGeometry.h"

#include <Document/CanvasSampling.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <string_view>

namespace congregation::native {
namespace {
// A layer inherits visibility through every structural ancestor. Malformed
// relationships are rejected rather than interpreted as visible targets.
std::expected<bool, std::string> group_visible(const iiSharedCanvas::Document& document,
                                                std::string_view layer_id) {
    const auto& groups = document.relations.groups;
    auto group = groups.groupOf(layer_id);
    std::size_t depth = 0;
    while (!group.empty()) {
        if (++depth > groups.groups().size()) return std::unexpected("Invalid layer group hierarchy");
        const auto* parent = groups.find(group);
        if (!parent) return std::unexpected("A layer group is missing");
        if (!parent->visible) return false;
        group = parent->parentId;
    }
    return true;
}
} // namespace

std::expected<SnapLayerTargets, std::string>
collect_snap_layer_targets(const SnapLayerTargetRequest& request) {
    using namespace iiSharedCanvas;
    const auto& document = request.document;
    if (request.frame >= document.timeline.frameCount)
        return std::unexpected("The snap frame is outside the document timeline");
    if (document.layers.size() > request.maximum_layers ||
        request.excluded_layer_ids.size() > request.maximum_layers ||
        document.layers.size() > std::numeric_limits<std::size_t>::max() / 2)
        return std::unexpected("Layer snap target count exceeds its work budget");
    try {
        std::vector<std::string_view> excluded;
        excluded.reserve(request.excluded_layer_ids.size());
        for (const auto& id : request.excluded_layer_ids) excluded.emplace_back(id);
        std::sort(excluded.begin(), excluded.end());
        SnapLayerTargets targets;
        targets.x.reserve(document.layers.size() * 2);
        targets.y.reserve(document.layers.size() * 2);
        auto remaining = request.maximum_pixels;
        for (const auto& layer : document.layers) {
            const auto& properties = layerProperties(layer);
            if (std::binary_search(excluded.begin(), excluded.end(), properties.id) ||
                !properties.visible || !layerExistsAt(document, layer, request.frame) ||
                layerRole(layer) != LayerRole::Artwork) continue;
            const auto visible = group_visible(document, properties.id);
            if (!visible) return std::unexpected(visible.error());
            if (!*visible) continue;
            if (properties.artboardId) {
                const auto* artboard = findArtboard(document, *properties.artboardId);
                if (!artboard) return std::unexpected("A layer artboard is missing");
                if (!artboard->visible) continue;
            }
            if (!std::isfinite(properties.opacity) || properties.opacity < 0 || properties.opacity > 1 ||
                !std::isfinite(properties.appearance.fillOpacity) || properties.appearance.fillOpacity < 0 ||
                properties.appearance.fillOpacity > 1)
                return std::unexpected("A layer has invalid opacity");
            if (properties.opacity == 0) continue;
            const auto sampled = sampleLayerAt(document, layer, request.frame);
            if (!std::isfinite(sampled.opacity) || sampled.opacity < 0 || sampled.opacity > 1)
                return std::unexpected("A sampled layer has invalid opacity");
            if (sampled.opacity == 0) continue;
            // A dynamic layer before its first authored frame has no target,
            // including when its later appearance cannot yet be measured.
            if (std::holds_alternative<DynamicBitmapLayer>(layer) ||
                std::holds_alternative<DynamicVectorLayer>(layer)) {
                const auto* source = keyframedLayerSource(layer);
                if (source && (source->frameIndices.empty() || request.frame < source->frameIndices.front()))
                    continue;
            }
            const auto& appearance = properties.appearance;
            if ((appearance.rasterMask && appearance.rasterMask->enabled) ||
                (appearance.vectorMask && appearance.vectorMask->enabled) ||
                (appearance.maskStackEnabled && !appearance.maskStack.empty()) ||
                appearance.clippedToBelow || appearance.blendIf)
                return std::unexpected("Cannot measure masked or clipped snap target content");
            const auto bounds = properties.artboardId && request.artboard_bounds
                ? request.artboard_bounds(document,layer,request.frame,remaining)
                : measure_snap_layer_content(document,layer,request.frame,remaining);
            if (!bounds) return std::unexpected(bounds.error());
            if (properties.artboardId && request.artboard_bounds && bounds->any &&
                (!std::isfinite(bounds->left) || !std::isfinite(bounds->top) ||
                 !std::isfinite(bounds->right) || !std::isfinite(bounds->bottom) ||
                 bounds->right<=bounds->left || bounds->bottom<=bounds->top))
                return std::unexpected("The rendered artboard snap bounds are invalid");
            if (!bounds->any || (!properties.artboardId && appearance.fillOpacity == 0)) continue;
            targets.x.push_back(bounds->left);
            targets.x.push_back(bounds->right);
            targets.y.push_back(bounds->top);
            targets.y.push_back(bounds->bottom);
        }
        return targets;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to collect layer snap targets");
    }
}
} // namespace congregation::native

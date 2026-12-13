#include "LayerSlicePlan.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Bounds from effects and masks cannot be safely inferred from source alpha.
// Refuse these cases until their full appearance can be measured exactly.
bool unsupported_appearance(const LayerProperties& properties) {
    const auto& a=properties.appearance;
    return (a.rasterMask && a.rasterMask->enabled) ||
           (a.vectorMask && a.vectorMask->enabled) ||
           (a.maskStackEnabled && !a.maskStack.empty()) || a.clippedToBelow || bool(a.blendIf);
}

// The caller owns both shared allowances. Each frame and each examined pixel
// is charged once, even when the sampled layer later yields an empty result.
std::expected<CanvasRegion,std::string> measure_all_frames(
    const Document& document,const Layer& layer,std::uint64_t& frames,std::uint64_t& pixels) {
    if (!document.timeline.frameCount || document.timeline.frameCount>frames)
        return std::unexpected("Slice frame work exceeds its allowance");
    if (unsupported_appearance(layerProperties(layer)))
        return std::unexpected("Cannot determine masked or clipped slice bounds");
    // A group mask can clip any descendant independently of the layer's own
    // appearance. Do not advertise raw alpha as the final visible boundary.
    auto group=document.relations.groups.groupOf(layerProperties(layer).id);
    std::size_t depth=0;
    while (!group.empty()) {
        if (++depth>document.relations.groups.groups().size())
            return std::unexpected("Invalid slice group hierarchy");
        const auto* ancestor=document.relations.groups.find(group);
        if (!ancestor) return std::unexpected("A slice group is unavailable");
        if (ancestor->mask && ancestor->mask->enabled)
            return std::unexpected("Cannot determine slice bounds through a group mask");
        group=ancestor->parentId;
    }
    LayerContentBounds total;
    for (std::uint64_t index=0;index<document.timeline.frameCount;++index) {
        --frames;
        const auto frame=static_cast<FrameIndex>(index);
        if (!layerExistsAt(document,layer,frame)) continue;
        const auto bounds=measure_snap_layer_content(document,layer,frame,pixels);
        if (!bounds) return std::unexpected(bounds.error());
        if (!bounds->any) continue;
        if (!total.any) total=*bounds;
        else {
            total.left=std::min(total.left,bounds->left); total.top=std::min(total.top,bounds->top);
            total.right=std::max(total.right,bounds->right); total.bottom=std::max(total.bottom,bounds->bottom);
        }
    }
    if (!total.any) return std::unexpected("A layer slice requires nonempty content");
    const double left=std::floor(total.left), top=std::floor(total.top);
    const double right=std::ceil(total.right), bottom=std::ceil(total.bottom);
    constexpr double minimum=double(std::numeric_limits<std::int32_t>::min());
    constexpr double maximum=double(std::numeric_limits<std::int32_t>::max());
    if (left<minimum || top<minimum || left>maximum || top>maximum ||
        right<=left || bottom<=top || right-left>maximum || bottom-top>maximum)
        return std::unexpected("Slice bounds are outside the representable canvas domain");
    return CanvasRegion{{static_cast<std::int32_t>(left),static_cast<std::int32_t>(top)},
                        {static_cast<std::int32_t>(right-left),static_cast<std::int32_t>(bottom-top)}};
}
}

std::expected<SelectionLayerRelations,std::string>
plan_new_layer_slice(const Document& document,std::string_view layer_id,std::string slice_id,
                     const LayerSliceBudgets& budget) {
    try {
        if (slice_id.empty() || layer_id.empty() || document.relations.slices.size()>=budget.maximum_slices ||
            !document.relations.validate(document).empty())
            return std::unexpected("Invalid slice identity, relationships or count allowance");
        const auto* layer=findLayer(document,std::string(layer_id));
        if (!layer) return std::unexpected("The selected layer is unavailable");
        for (const auto& slice:document.relations.slices)
            if (slice.id==slice_id || slice.layerId==layer_id)
                return std::unexpected("The slice identity or layer is already used");
        auto frames=budget.maximum_frames, pixels=budget.maximum_pixels;
        if (const auto bounds=measure_all_frames(document,*layer,frames,pixels); !bounds)
            return std::unexpected(bounds.error());
        auto next=document.relations;
        next.slices.push_back({std::move(slice_id),std::string(layer_id)});
        if (const auto error=next.validate(document); !error.empty()) return std::unexpected(error);
        return next;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to plan a layer slice"); }
      catch (const std::length_error&) { return std::unexpected("The layer slice plan exceeds the container limit"); }
}

std::expected<SelectionLayerRelations,std::string> plan_clear_layer_slices(const Document& document) {
    try {
        if (const auto error=document.relations.validate(document); !error.empty()) return std::unexpected(error);
        auto next=document.relations; next.slices.clear(); return next;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to clear slices"); }
      catch (const std::length_error&) { return std::unexpected("Slice relations exceed the container limit"); }
}

std::expected<DerivedLayerSlices,std::string>
derive_layer_slices(const Document& document,const LayerSliceBudgets& budget,
                    std::span<const std::string> excluded_layer_ids) {
    try {
        if (document.canvasMode!=CanvasMode::Finite || document.relations.slices.size()>budget.maximum_slices ||
            excluded_layer_ids.size()>budget.maximum_slices ||
            !document.relations.validate(document).empty())
            return std::unexpected("Slice layout requires a finite canvas and valid bounded relationships");
        DerivedLayerSlices result;
        std::vector<CanvasRegion> occupied;
        result.layers.reserve(document.relations.slices.size()); occupied.reserve(document.relations.slices.size());
        auto frames=budget.maximum_frames, pixels=budget.maximum_pixels;
        for (const auto& slice:document.relations.slices) {
            if (std::ranges::find(excluded_layer_ids,slice.layerId)!=excluded_layer_ids.end()) continue;
            const auto* layer=findLayer(document,slice.layerId);
            if (!layer) return std::unexpected("A layer slice target is unavailable");
            auto bounds=measure_all_frames(document,*layer,frames,pixels);
            if (!bounds) return std::unexpected(bounds.error());
            occupied.push_back(*bounds);
            result.layers.push_back({slice.id,slice.layerId,*bounds});
        }
        auto automatic=LayerSliceLayout{}.execute({canvasRegion(document),occupied,budget.maximum_layout_work});
        if (!automatic) return std::unexpected(std::string(automatic.error()));
        result.automatic=std::move(*automatic); return result;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to derive slice bounds"); }
      catch (const std::length_error&) { return std::unexpected("The slice layout exceeds the container limit"); }
}
} // namespace congregation::native

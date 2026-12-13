#pragma once
#include "LayerContentGeometry.h"
#include <Document/CanvasSampling.h>
#include <Document/TransparentBoundsScanner.h>
#include <iiSharedCanvas>
#include <Render/LayerRasterizationPass.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>

namespace congregation::native {
// Measure ordinary, unmasked source geometry without clipping it to the
// document. This lets layer-edge and fit commands include content outside the
// finite canvas. A disengaged optional asks the caller to use a rendered
// fallback for unsupported appearances. The shared pixel counter is reduced
// by the SDK scan even when a later validation fails.
[[nodiscard]] inline std::optional<iiSharedCanvas::CanvasBoundsResult> try_unclipped_layer_bounds(
    const iiSharedCanvas::Document& document,std::string_view id,iiSharedCanvas::FrameIndex frame,
    std::uint64_t& remaining_pixels)
{
    using namespace iiSharedCanvas;
    if (frame>=document.timeline.frameCount) return CanvasBoundsResult{{},"Invalid layer frame"};
    const auto* layer=findLayer(document,std::string(id));
    if (!layer) return CanvasBoundsResult{{},"Select a layer to fit"};
    if (!layerExistsAt(document,*layer,frame) || !sampleLayerAt(document,*layer,frame).visible)
        return CanvasBoundsResult{};
    const auto& properties=layerProperties(*layer);const auto& appearance=properties.appearance;
    if (properties.artboardId || appearance.clippedToBelow || appearance.blendIf ||
        (appearance.rasterMask && appearance.rasterMask->enabled) ||
        (appearance.vectorMask && appearance.vectorMask->enabled) ||
        (appearance.maskStackEnabled && std::ranges::any_of(appearance.maskStack,[](const auto& entry){return entry.mask.enabled;})))
        return std::nullopt;
    auto group=document.relations.groups.groupOf(id);std::size_t depth=0;
    while (!group.empty()) {
        const auto* item=document.relations.groups.find(group);
        if (!item || ++depth>document.relations.groups.groups().size())
            return CanvasBoundsResult{{},"Invalid layer group hierarchy"};
        if (!item->visible) return CanvasBoundsResult{};
        if (item->mask && item->mask->enabled) return std::nullopt;
        group=item->parentId;
    }
    const auto measured=measure_snap_layer_content(document,*layer,frame,remaining_pixels);
    if (!measured) return std::nullopt;
    if (!measured->any) return CanvasBoundsResult{};
    const auto left=std::floor(measured->left),top=std::floor(measured->top);
    const auto right=std::ceil(measured->right),bottom=std::ceil(measured->bottom);
    constexpr double low=double(std::numeric_limits<std::int32_t>::min());
    constexpr double high=double(std::numeric_limits<std::int32_t>::max());
    if (left<low || top<low || right>high || bottom>high || right<=left || bottom<=top ||
        right-left>high || bottom-top>high)
        return CanvasBoundsResult{{},"Layer bounds exceed the document coordinate range"};
    return CanvasBoundsResult{CanvasRegion{{std::int32_t(left),std::int32_t(top)},
        {std::int32_t(right-left),std::int32_t(bottom-top)}},{}};
}

// Synchronous application orchestration: the borrowed document and identifier
// must remain alive and unchanged during the call. The returned region/error
// is independent of them. No document, history or view state is modified.
// The caller supplies the frame, search area and total raster work budget.
[[nodiscard]] inline iiSharedCanvas::CanvasBoundsResult selected_layer_content_bounds(
    const iiSharedCanvas::Document& document, std::string_view id, iiSharedCanvas::FrameIndex frame,
    iiSharedCanvas::CanvasRegion region, std::size_t maximum_pixels)
{
    using namespace iiSharedCanvas;
    if (frame>=document.timeline.frameCount || region.extent.width<=0 || region.extent.height<=0 ||
        std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height)>maximum_pixels)
        return {{},"The layer search area or frame exceeds the available bounds"};
    const auto found=std::find_if(document.layers.begin(),document.layers.end(),
        [&](const auto& layer) {return layerProperties(layer).id==id;});
    if (found==document.layers.end()) return {{},"Select a layer to fit"};
    auto group=document.relations.groups.groupOf(id);
    std::size_t depth=0;
    while (!group.empty()) {
        const auto* entry=document.relations.groups.find(group);
        if (!entry || !entry->visible || ++depth>document.relations.groups.groups().size())
            return {{},"The selected layer group is hidden or invalid"};
        group=entry->parentId;
    }
    try {
        const FrameRenderTileRequest request{region,region.extent,RasterSampling::Nearest};
        const auto layer=renderFrameLayerTiles(document,frame,
            std::size_t(std::distance(document.layers.begin(),found)),{request});
        const auto raster=LayerRasterizationPass{}(layer,request,true);
        if (!raster.ok()) return {{},raster.message};
        return TransparentBoundsScanner{}(raster.pixels,region.origin,0,maximum_pixels);
    } catch (const std::bad_alloc&) {
        return {{},"Insufficient memory to calculate layer bounds"};
    }
}

// Resolve artboard-owned content through the SDK's single-layer renderer,
// which applies the board transform and actual clipping before alpha scanning.
// The owner explicitly supplies the finite shared work budget and keeps the
// document immutable. Group compositing that can change coverage is rejected
// because a single isolated layer cannot reproduce it. Returned bounds are
// raster-pixel edges, matching the rendered board rather than an unclipped
// source rectangle; no document, history or external resource is modified.
[[nodiscard]] inline std::expected<LayerContentBounds,std::string> measure_artboard_snap_content(
    const iiSharedCanvas::Document& document,const iiSharedCanvas::Layer& layer,
    iiSharedCanvas::FrameIndex frame,std::uint64_t& remaining_pixels)
{
    using namespace iiSharedCanvas;
    const auto& properties=layerProperties(layer);
    if (findLayer(document,properties.id)!=&layer)
        return std::unexpected("The snap layer is not owned by the document");
    if (!properties.artboardId) return std::unexpected("The snap layer has no artboard");
    const auto* board=findArtboard(document,*properties.artboardId);
    if (!board || board->region.extent.width<=0 || board->region.extent.height<=0)
        return std::unexpected("The snap layer artboard is invalid");
    if (!board->visible) return LayerContentBounds{};
    auto group=document.relations.groups.groupOf(properties.id);std::size_t depth=0;
    while (!group.empty()) {
        const auto* item=document.relations.groups.find(group);
        if (!item || ++depth>document.relations.groups.groups().size())
            return std::unexpected("Invalid layer group hierarchy");
        if (!item->visible) return LayerContentBounds{};
        if ((item->mask && item->mask->enabled) ||
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            (item->vectorMask && item->vectorMask->enabled) ||
#endif
            item->appearance!=LayerGroupAppearance{})
            return std::unexpected("Artboard snap bounds require group-aware composition");
        group=item->parentId;
    }
    const auto count=std::uint64_t(board->region.extent.width)*std::uint64_t(board->region.extent.height);
    if (!count || count>remaining_pixels || count>std::numeric_limits<std::size_t>::max())
        return std::unexpected("Artboard snap bounds exceed the pixel budget");
    remaining_pixels-=count;
    const auto measured=selected_layer_content_bounds(document,properties.id,frame,board->region,std::size_t(count));
    if (!measured.ok()) return std::unexpected(measured.error);
    if (!measured.bounds) return LayerContentBounds{};
    const auto region=*measured.bounds;
    return LayerContentBounds{true,double(region.origin.x),double(region.origin.y),
        double(region.origin.x)+region.extent.width,double(region.origin.y)+region.extent.height};
}
} // namespace congregation::native

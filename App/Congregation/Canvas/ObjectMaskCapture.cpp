#include "ObjectMaskCapture.h"
#include "EmbeddedRenderBudget.h"
#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {
// Widen exclusive boundaries before arithmetic to reject overflow safely.
bool contains(iiSharedCanvas::CanvasRegion domain,iiSharedCanvas::CanvasRegion region) noexcept {
    const auto valid=[](iiSharedCanvas::CanvasRegion value) {
        constexpr auto upper=std::int64_t(std::numeric_limits<std::int32_t>::max())+1;
        return value.extent.width>0 && value.extent.height>0 &&
            std::int64_t(value.origin.x)+value.extent.width<=upper &&
            std::int64_t(value.origin.y)+value.extent.height<=upper;
    };
    return valid(domain) && valid(region) && region.origin.x>=domain.origin.x && region.origin.y>=domain.origin.y &&
        std::int64_t(region.origin.x)+region.extent.width<=std::int64_t(domain.origin.x)+domain.extent.width &&
        std::int64_t(region.origin.y)+region.extent.height<=std::int64_t(domain.origin.y)+domain.extent.height;
}
}

std::expected<SemanticSelectionImage,std::string>
capture_object_mask_source(const ObjectMaskCaptureRequest& request) {
    using namespace iiSharedCanvas;
    const auto& document=request.document; const auto& region=request.region;
    const auto index=layerIndex(document,std::string(request.layer_id));
    if (!index || !request.maximum_dimension || !request.maximum_pixels ||
        request.frame>=document.timeline.frameCount || !contains(canvasRegion(document),region) ||
        std::uint32_t(region.extent.width)>request.maximum_dimension ||
        std::uint32_t(region.extent.height)>request.maximum_dimension ||
        std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height)>request.maximum_pixels ||
        std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height)>
            std::numeric_limits<std::size_t>::max()/4)
        return std::unexpected("The source layer, frame, region or capture limit is invalid");
    try {
        const auto& groups=document.relations.groups;
        auto parent=groups.groupOf(request.layer_id);
        for (std::size_t depth=0; !parent.empty(); ++depth) {
            const auto* group=groups.find(parent);
            if (!group || !group->visible || depth>=groups.groups().size())
                return std::unexpected("The source layer is hidden or has invalid parent groups");
            parent=group->parentId;
        }
        EmbeddedRenderBudget embedded{request.maximum_pixels};
        if (auto checked=inspect_embedded_canvases(document,request.frame,embedded,0); !checked)
            return std::unexpected(checked.error());
        const FrameRenderTileRequest tile{region,region.extent,RasterSampling::Nearest};
        auto selected=renderFrameLayerTiles(document,request.frame,*index,{tile});
        if (!selected.ok() || !selected.visible || !selected.spatial || selected.adjustment ||
            selected.clippedToBelow || selected.blendIf || selected.tiles.size()!=1)
            return std::unexpected("The selected layer cannot be isolated for object detection");
        // The source is evaluated alone over transparency, while ancestor
        // groups still supply masks and visibility. Artboard backgrounds and
        // backdrop blend modes are intentionally excluded from detection.
        selected.layerIndex=0; selected.artboardId.reset(); selected.blendMode=RasterBlendMode::SourceOver;
        FrameLayerBatchRenderResult batch;
        batch.requests.push_back(tile); batch.groups=groups; batch.layers.push_back(std::move(selected));
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        // Detached composition must retain the vector assets of all ancestor
        // groups; otherwise isolation would bypass their document-space masks.
        for (const auto& group:groups.groups()) if (group.vectorMask) {
            const auto* vector=findVectorAsset(document,group.vectorMask->assetId);
            if (!vector) return std::unexpected("A group vector mask is unavailable");
            if (std::ranges::find(batch.groupVectorMaskAssets,vector->id,&VectorAsset::id)==batch.groupVectorMaskAssets.end())
                batch.groupVectorMaskAssets.push_back(*vector);
        }
#endif
        auto composite=composeFrameLayers(batch);
        const auto count=std::size_t(region.extent.width)*std::size_t(region.extent.height);
        if (!composite.ok() || composite.tiles.size()!=1 || composite.tiles.front().pixels.pixels.size()!=count)
            return std::unexpected("The selected layer could not be rendered completely");
        ii::visual::image::Image image{std::uint32_t(region.extent.width),std::uint32_t(region.extent.height),
                                       std::vector<std::uint8_t>(count*4),{}};
        for (std::size_t i=0;i<count;++i) {
            const auto pixel=composite.tiles.front().pixels.pixels[i];
            image.rgba[i*4]=std::uint8_t(pixel>>16); image.rgba[i*4+1]=std::uint8_t(pixel>>8);
            image.rgba[i*4+2]=std::uint8_t(pixel); image.rgba[i*4+3]=std::uint8_t(pixel>>24);
        }
        return SemanticSelectionImage{region,std::move(image)};
    } catch (const std::exception&) {
        return std::unexpected("The selected layer could not be prepared");
    }
}
} // namespace congregation::native

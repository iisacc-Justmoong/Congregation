#include "Scene3DWorkPath.h"
#include <Render/FrameRenderer.h>
#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<::RasterLayer,std::string> capture_scene_3d_path_alpha(const iiSharedCanvas::Document& document,
        std::string_view layer_id,iiSharedCanvas::FrameIndex frame,iiSharedCanvas::CanvasRegion region,
        std::size_t maximum_pixels) {
    using namespace iiSharedCanvas;
    const auto index=layerIndex(document,std::string(layer_id));
    if (!index || frame>=document.timeline.frameCount || region.extent.width<=0 || region.extent.height<=0 ||
        !maximum_pixels || std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height)>maximum_pixels)
        return std::unexpected("The 3D contour region exceeds its pixel budget");
    const auto* layer=std::get_if<StaticBitmapLayer>(&document.layers[*index]);
    const auto* asset=layer ? findRasterAsset(document,layer->content.assetId) : nullptr;
    if (!asset || !asset->scene3D) return std::unexpected("Select a 3D layer before making a work path");
    try {
        const auto& groups=document.relations.groups;
        auto parent=groups.groupOf(layer_id);
        for (std::size_t depth=0;!parent.empty();++depth) {
            const auto* group=groups.find(parent);
            if (!group || !group->visible || depth>=groups.groups().size())
                return std::unexpected("The 3D layer or its parent group is hidden");
            parent=group->parentId;
        }
        const FrameRenderTileRequest tile{region,region.extent,RasterSampling::Nearest};
        auto selected=renderFrameLayerTiles(document,frame,*index,{tile});
        if (!selected.ok() || !selected.visible || !selected.spatial || selected.adjustment ||
            selected.clippedToBelow || selected.blendIf || selected.tiles.size()!=1)
            return std::unexpected("The 3D layer cannot be isolated from its backdrop");
        selected.layerIndex=0;selected.artboardId.reset();selected.blendMode=RasterBlendMode::SourceOver;
        FrameLayerBatchRenderResult batch;batch.requests.push_back(tile);batch.groups=groups;
        batch.layers.push_back(std::move(selected));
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
            return std::unexpected("The 3D layer could not be rendered for tracing");
        return std::move(composite.tiles.front().pixels);
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

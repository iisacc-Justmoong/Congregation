#include "Scene3DLayerCapture.h"

#include <algorithm>
#include <new>
#include <set>

namespace congregation::native {
using namespace iiSharedCanvas;

std::expected<Scene3DLayerCapturePlan,std::string> plan_scene_3d_layer_capture(
    const Document& document,std::span<const std::string> selected,std::string_view active,
    CanvasRegion region,std::size_t maximum_layers,std::size_t maximum_pixels,std::uint64_t maximum_work)
{
    try {
        if (document.colorEncoding)
            return std::unexpected("A native-color document needs a color-aware 3D conversion");
        if (selected.empty() || selected.size()>maximum_layers || region.extent.width<=0 || region.extent.height<=0)
            return std::unexpected("Select compatible layers on one canvas");
        const auto pixels=std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height);
        if (pixels>maximum_pixels || !maximum_work || selected.size()>maximum_work/pixels)
            return std::unexpected("The 3D layer capture exceeds its pixel or work budget");
        std::set<std::string_view> wanted;
        for (const auto& id:selected) if (id.empty() || !wanted.insert(id).second)
            return std::unexpected("The selected layers must have distinct identities");
        Scene3DLayerCapturePlan plan;plan.active=active;plan.region=region;
        bool first=true,found_active=false;std::size_t last=0;
        for (std::size_t index=0;index<document.layers.size();++index) {
            const auto& item=document.layers[index];const auto& p=layerProperties(item);
            if (!wanted.contains(p.id)) continue;
            const auto* source=staticLayerSource(item);
            const auto* asset=source ? findAsset(document,source->assetId) : nullptr;
            if (layerRole(item)!=LayerRole::Artwork || !source || !asset ||
                (!std::holds_alternative<StaticBitmapLayer>(item) && !std::holds_alternative<StaticVectorLayer>(item)) ||
                (!std::holds_alternative<RasterAsset>(*asset) && !std::holds_alternative<ChunkedRasterAsset>(*asset) &&
                 !std::holds_alternative<VectorAsset>(*asset) && !std::holds_alternative<FillLayerContent>(*asset)) ||
                p.frameRange || !p.motion.empty() || p.blendMode!=RasterBlendMode::SourceOver ||
                p.appearance.clippedToBelow || p.appearance.blendIf)
                return std::unexpected("3D layer capture requires static layers without backdrop-dependent blending or clipping");
            const auto lock=document.relations.locks.effective(document,p.id);
            if (hasLayerLock(lock,LayerLock::Structure) || hasLayerLock(lock,LayerLock::Pixels) ||
                hasLayerLock(lock,LayerLock::Transparency))
                return std::unexpected("Unlock the selected layers before creating a 3D layer");
            const auto group=std::string(document.relations.groups.groupOf(p.id));
            if (first) {plan.group=group;plan.artboard=p.artboardId;first=false;}
            else if (index!=last+1 || group!=plan.group || p.artboardId!=plan.artboard)
                return std::unexpected("Selected layers must be contiguous siblings on the same canvas");
            if (p.id==active) found_active=true;
            plan.layers.push_back(p.id);last=index;
        }
        if (plan.layers.size()!=selected.size() || !found_active)
            return std::unexpected("The active selection is no longer available");
        if (last+1<document.layers.size() && layerProperties(document.layers[last+1]).appearance.clippedToBelow)
            return std::unexpected("A clipped layer depends on the selected stack");
        if (plan.artboard) {
            const auto* board=findArtboard(document,*plan.artboard);
            if (!board || board->geometry || board->region!=region)
                return std::unexpected("The selected artboard needs an axis-aligned canvas");
        } else if (canvasRegion(document)!=region)
            return std::unexpected("The selected layers do not use the active document canvas");
        plan.insertion_index=last+1;
        return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to plan the 3D layer capture");}
}

std::expected<::RasterLayer,std::string> capture_scene_3d_layer_composite(
    const Document& document,FrameIndex frame,const Scene3DLayerCapturePlan& plan)
{
    try {
        if (frame>=document.timeline.frameCount) return std::unexpected("The document frame is unavailable");
        FrameRenderTileRequest request{plan.region,plan.region.extent,RasterSampling::Nearest};
        FrameLayerBatchRenderResult batch;batch.requests.push_back(request);batch.layers.reserve(plan.layers.size());
        for (const auto& id:plan.layers) {
            const auto at=std::find_if(document.layers.begin(),document.layers.end(),
                [&](const auto& layer) {return layerProperties(layer).id==id;});
            if (at==document.layers.end()) return std::unexpected("A 3D source layer is unavailable");
            auto layer=renderFrameLayerTiles(document,frame,std::size_t(at-document.layers.begin()),{request});
            if (!layer.ok()) return std::unexpected(layer.message.empty() ? "Cannot render a 3D source layer" : layer.message);
            layer.layerIndex=batch.layers.size();layer.artboardId.reset();
            batch.layers.push_back(std::move(layer));
        }
        auto result=composeFrameLayers(batch);
        if (!result.ok() || result.tiles.size()!=1)
            return std::unexpected(result.message.empty() ? "Cannot composite 3D source layers" : result.message);
        return std::move(result.tiles.front().pixels);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to capture the 3D source layers");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

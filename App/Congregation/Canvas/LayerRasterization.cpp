#include "LayerRasterization.h"
#include "EmbeddedRenderBudget.h"
#include "ShapeRasterization.h"
#include "VideoRasterization.h"
#include <Document/LinkedAssetResolver.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <set>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// Changing the source origin must not move linked masks in document space.
// The containing layer transform is adjusted separately by the caller.
bool translate_linked_masks(LayerAppearance& appearance,double x,double y) noexcept {
    const auto translate=[&](LayerMask& mask) {
        if (!mask.linkedToLayer) return true;
        mask.transform.translationX-=x;mask.transform.translationY-=y;
        return std::isfinite(mask.transform.translationX) && std::isfinite(mask.transform.translationY);
    };
    for (auto* mask:{&appearance.rasterMask,&appearance.vectorMask,&appearance.filterMask})
        if (*mask && !translate(**mask)) return false;
    for (auto& entry:appearance.maskStack) if (!translate(entry.mask)) return false;
    return true;
}

// A single uniformly colored vector region can retain the source geometry as
// its editable mask while its fill becomes pixels. Mixed fills and strokes
// cannot be represented by one fill plus one vector mask without losing data.
std::optional<std::uint32_t> uniform_vector_fill(const VectorAsset& source) {
    if (source.shape) return source.shape->color;
    std::optional<std::uint32_t> color;
    std::size_t filled_paths=0;
    for (const auto& path:source.paths) {
        if (path.stroke) return {};
        if (path.fill) {
            if (color && *color!=path.fill->argb) return {};
            color=path.fill->argb;
            ++filled_paths;
        }
    }
    // Overlapping translucent paths accumulate opacity; a single solid fill
    // behind a union mask would change their compositing.
    if (color && (*color>>24)!=255 && filled_paths>1) return {};
    return color;
}
}

std::expected<std::vector<RasterizedLayerContent>,std::string>
prepare_layer_rasterization(const LayerRasterizationRequest& request) try {
    if (request.frame>=request.document.timeline.frameCount || !request.maximum_pixels ||
        !request.maximum_history_bytes || !request.maximum_layers || !request.maximum_source_frames || !request.maximum_work)
        return std::unexpected("Invalid rasterization frame or resource limits");
    if (request.document.colorEncoding && request.mode!=LayerRasterizationMode::type)
        return std::unexpected("This color mode requires color-aware rasterization");
    std::vector<std::string> ids;
    if (request.mode==LayerRasterizationMode::all) {
        if (request.document.layers.size()>request.maximum_layers)
            return std::unexpected("The document exceeds the rasterization layer budget");
        for (const auto& layer:request.document.layers) ids.push_back(layerProperties(layer).id);
    } else ids.assign(request.layer_ids.begin(),request.layer_ids.end());
    if (ids.empty() || ids.size()>request.maximum_layers)
        return std::unexpected("Select layers within the rasterization layer budget");

    std::set<std::string> unique;
    std::vector<std::string> shapes,videos,other;
    for (const auto& id:ids) {
        if (id.empty() || !unique.insert(id).second) return std::unexpected("Layer identities must be unique");
        const auto* layer=findLayer(request.document,id);
        if (!layer) return std::unexpected("A selected layer is unavailable");
        const auto* source=staticLayerSource(*layer);
        const auto* asset=source ? findAsset(request.document,source->assetId) : nullptr;
        const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
        const bool text=raster && raster->textSource;
        const bool vector=std::holds_alternative<StaticVectorLayer>(*layer);
        const bool fill=asset && std::holds_alternative<FillLayerContent>(*asset);
        const bool linked=asset && std::holds_alternative<LinkedCanvasAsset>(*asset);
        const auto* dynamic=std::get_if<DynamicBitmapLayer>(layer);
#if CONGREGATION_LAYER_SLICE_API
        const bool dynamic_video=dynamic && !dynamic->originalFrames.empty();
#else
        const bool dynamic_video=false;
#endif
        const bool video=std::holds_alternative<VideoLayer>(*layer) || dynamic_video;
        bool eligible=false;
        switch (request.mode) {
        case LayerRasterizationMode::type: eligible=text;break;
        case LayerRasterizationMode::fill_content: eligible=vector || fill;break;
        case LayerRasterizationMode::smart_object: eligible=linked;break;
        case LayerRasterizationMode::selected:
        case LayerRasterizationMode::all: eligible=vector || fill || linked || video || (raster && (raster->scene3D || text));break;
        }
        if (!eligible) {
            if (request.mode==LayerRasterizationMode::fill_content || request.mode==LayerRasterizationMode::smart_object ||
                request.mode==LayerRasterizationMode::type)
                return std::unexpected("Every selected layer must have the requested content type");
            if (std::holds_alternative<DynamicVectorLayer>(*layer))
                return std::unexpected("Animated vector content cannot yet be rasterized safely");
            continue;
        }
        if (request.document.relations.locks.effective(request.document,id)!=LayerLock::None)
            return std::unexpected("Unlock the layers before rasterizing their content");
        if (vector && request.mode!=LayerRasterizationMode::fill_content) shapes.push_back(id);
        else if (video) videos.push_back(id);
        else other.push_back(id);
    }
    if (shapes.empty() && videos.empty() && other.empty())
        return std::unexpected("No selected content can be rasterized");

    std::size_t remaining=request.maximum_pixels;
    std::vector<RasterizedLayerContent> result;result.reserve(shapes.size()+videos.size()+other.size());
    const auto charge=[&](std::size_t count) {if (count>remaining) return false;remaining-=count;return true;};
    if (!shapes.empty()) {
        auto prepared=prepare_shape_rasterization({request.document,shapes,remaining,request.maximum_work});
        if (!prepared) return std::unexpected(prepared.error());
        for (auto& item:*prepared) {
            const auto* layer=findLayer(request.document,item.layer_id);
            const auto* source=layer ? staticLayerSource(*layer) : nullptr;
            if (!source || !charge(item.pixels.pixels.size())) return std::unexpected("The rasterization pixel budget was exceeded");
            auto properties=layerProperties(*layer);auto& t=properties.transform;
            t.m11/=item.density_x;t.m12/=item.density_x;t.m21/=item.density_y;t.m22/=item.density_y;
            const auto rescale=[&](LayerMask& mask) {
                if (!mask.linkedToLayer) return true;
                auto& m=mask.transform;
                m.m11*=item.density_x;m.m21*=item.density_x;m.translationX*=item.density_x;
                m.m12*=item.density_y;m.m22*=item.density_y;m.translationY*=item.density_y;
                return std::isfinite(m.m11)&&std::isfinite(m.m12)&&std::isfinite(m.m21)&&std::isfinite(m.m22)&&
                    std::isfinite(m.translationX)&&std::isfinite(m.translationY);
            };
            for (auto* mask:{&properties.appearance.rasterMask,&properties.appearance.vectorMask,&properties.appearance.filterMask})
                if (*mask && !rescale(**mask)) return std::unexpected("A linked mask transform is invalid");
            for (auto& entry:properties.appearance.maskStack)
                if (!rescale(entry.mask)) return std::unexpected("A linked mask transform is invalid");
            result.push_back({item.layer_id,{source->assetId},std::move(properties),std::move(item.pixels),{}});
        }
    }
    if (!videos.empty()) {
        auto prepared=prepare_video_rasterization({request.document,videos,request.frame,remaining,
            request.maximum_history_bytes,request.maximum_layers,request.maximum_source_frames});
        if (!prepared) return std::unexpected(prepared.error());
        for (auto& item:*prepared) {
            const auto* layer=findLayer(request.document,item.layer_id);
            if (!layer) return std::unexpected("A video layer changed during rasterization");
            std::size_t count=item.pixels.pixels.size();
            if (item.chunks) for (const auto& chunk:item.chunks->chunks) {
                if (count>remaining || chunk.pixels.pixels.size()>remaining-count)
                    return std::unexpected("The rasterization pixel budget was exceeded");
                count+=chunk.pixels.pixels.size();
            }
            if (!charge(count)) return std::unexpected("The rasterization pixel budget was exceeded");
            std::set<std::string> originals{item.source_asset};
            const auto* video=std::get_if<VideoLayer>(layer);const auto* dynamic=std::get_if<DynamicBitmapLayer>(layer);
#if CONGREGATION_LAYER_SLICE_API
            if (video) for (const auto& entry:video->playback.editedFrames) originals.insert(entry.assetId);
            if (dynamic) for (const auto& entry:dynamic->originalFrames) originals.insert(entry.assetId);
            if (dynamic && dynamic->sourceFootage) for (const auto& id:dynamic->sourceFootage->frames) originals.insert(id);
#endif
            if (dynamic) for (const auto& owner:request.document.frames) for (const auto& key:owner.keyframes)
                if (key.layerId==item.layer_id) originals.insert(key.assetId);
            result.push_back({item.layer_id,{originals.begin(),originals.end()},layerProperties(*layer),
                              std::move(item.pixels),std::move(item.chunks)});
        }
    }
    for (const auto& id:other) {
        const auto* layer=findLayer(request.document,id);const auto* source=layer ? staticLayerSource(*layer) : nullptr;
        const auto* asset=source ? findAsset(request.document,source->assetId) : nullptr;
        if (!source || !asset) return std::unexpected("The layer content is unavailable");
        auto properties=layerProperties(*layer);::RasterLayer output;
        std::shared_ptr<const NativeRasterColor> native_color;
        if (const auto* vector=std::get_if<VectorAsset>(asset)) {
            const auto color=uniform_vector_fill(*vector);
            if (!color || properties.appearance.vectorMask || vector->viewport.width<=0 || vector->viewport.height<=0 ||
                !properties.motion.empty() || std::ranges::any_of(properties.appearance.filters,[](const auto& f){return f.enabled;}))
                return std::unexpected("This shape fill cannot retain its vector mask safely");
            // Validate the same geometry and bounded work used by ordinary
            // shape rasterization before retaining it as an editable mask.
            const std::vector<std::string> one{id};
            auto validation=prepare_shape_rasterization({request.document,one,remaining,request.maximum_work});
            if (!validation) return std::unexpected(validation.error());
            const auto count=std::uint64_t(vector->viewport.width)*std::uint64_t(vector->viewport.height);
            if (count>remaining) return std::unexpected("The fill exceeds the rasterization pixel budget");
            output=makeRasterLayer(vector->viewport.width,vector->viewport.height,*color);
            LayerMask mask;mask.assetId=source->assetId;mask.channel=MaskChannel::Alpha;mask.outsideCoverage=0;
            properties.appearance.vectorMask=std::move(mask);
        } else if (const auto* fill=std::get_if<FillLayerContent>(asset)) {
            if (fill->extent.width<=0 || fill->extent.height<=0 ||
                std::uint64_t(fill->extent.width)*std::uint64_t(fill->extent.height)>remaining)
                return std::unexpected("The fill exceeds the rasterization pixel budget");
            Document detached;detached.formatVersion=request.document.formatVersion;detached.extent=fill->extent;
            detached.assets.emplace_back(*fill);
            if (!fill->patternAssetId.empty()) {
                const auto* pattern=findAsset(request.document,fill->patternAssetId);
                const auto* raster=pattern ? std::get_if<RasterAsset>(pattern) : nullptr;
                if (!raster || raster->pixels.pixels.size()>request.maximum_history_bytes/sizeof(std::uint32_t))
                    return std::unexpected("The fill pattern is unavailable or exceeds the input budget");
                detached.assets.push_back(*pattern);
            }
            detached.layers.emplace_back(StaticBitmapLayer{{"fill-input","Fill"},StaticSource{fill->id}});
            auto rendered=renderFrameRegion(detached,0,{{0,0},fill->extent},fill->extent,RasterSampling::Nearest);
            if (!rendered.ok()) return std::unexpected(rendered.message);
            output=std::move(rendered.pixels);
        } else if (const auto* linked=std::get_if<LinkedCanvasAsset>(asset)) {
            Document detached;detached.assets.emplace_back(*linked);
            detached.layers.emplace_back(StaticBitmapLayer{{"linked-input","Linked"},StaticSource{linked->id}});
            EmbeddedRenderBudget budget{remaining,request.maximum_history_bytes,request.maximum_layers};
            if (auto checked=inspect_embedded_canvases(detached,0,budget,0);!checked)
                return std::unexpected(checked.error());
            SerializationLimits limits;limits.maximumEmbeddedCanvasBytes=std::min<std::uint64_t>(limits.maximumEmbeddedCanvasBytes,request.maximum_history_bytes);
            limits.maximumCanvasPixels=std::min<std::uint64_t>(limits.maximumCanvasPixels,remaining);
            auto rendered=LinkedAssetResolver::resolve(*linked,limits);
            if (!rendered.ok()) return std::unexpected(rendered.message);
            const auto x=double(rendered.origin.x),y=double(rendered.origin.y);
            if ((x!=0 || y!=0) && !properties.motion.empty())
                return std::unexpected("An animated embedded origin cannot yet be rebased safely");
            auto& t=properties.transform;
            t.translationX+=t.m11*x+t.m21*y;t.translationY+=t.m12*x+t.m22*y;
            if (!std::isfinite(t.translationX) || !std::isfinite(t.translationY) ||
                !translate_linked_masks(properties.appearance,x,y))
                return std::unexpected("The embedded layer transform exceeds the supported range");
            output=std::move(rendered.pixels);
        } else if (const auto* raster=std::get_if<RasterAsset>(asset);raster && (raster->scene3D || raster->textSource)) {
            if (raster->pixels.pixels.size()>remaining)
                return std::unexpected("The 3D preview exceeds the rasterization pixel budget");
            output=raster->pixels;
            native_color=raster->nativeColor;
        } else return std::unexpected("The selected content cannot be rasterized");
        if (output.width<=0 || output.height<=0 || std::uint64_t(output.width)*std::uint64_t(output.height)!=output.pixels.size() ||
            !charge(output.pixels.size())) return std::unexpected("The rasterization output exceeds its pixel budget");
        result.push_back({id,{source->assetId},std::move(properties),std::move(output),{},std::move(native_color)});
    }
    return result;
} catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare layer rasterization");}
  catch (const std::exception& error) {return std::unexpected(error.what());}
} // namespace congregation::native

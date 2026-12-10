#include "Scene3DPaintable.h"
#include "Canvas/SelectionStoragePolicy.h"
#include <Document/CanvasSampling.h>
#include <Render/FrameRenderer.h>
#include <Validation/Validation.h>
#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
bool contains(CanvasRegion outer,CanvasRegion inner) {
    return outer.extent.width>0 && outer.extent.height>0 && inner.extent.width>0 && inner.extent.height>0 &&
        inner.origin.x>=outer.origin.x && inner.origin.y>=outer.origin.y &&
        std::int64_t(inner.origin.x)+inner.extent.width<=std::int64_t(outer.origin.x)+outer.extent.width &&
        std::int64_t(inner.origin.y)+inner.extent.height<=std::int64_t(outer.origin.y)+outer.extent.height;
}
}

std::expected<Scene3DPaintableSnapshot,std::string> snapshot_scene_3d_paintable(
        const Document& source,std::string_view id,FrameIndex frame,std::size_t maximum_pixels,std::size_t maximum_bytes) {
    try {
        if (!maximum_pixels || !maximum_bytes || frame>=source.timeline.frameCount || !validate(source).ok())
            return std::unexpected("Invalid document or paintable-area budget");
        const auto* item=findLayer(source,std::string(id));
        const auto* layer=item ? std::get_if<StaticBitmapLayer>(item) : nullptr;
        const auto* asset=layer ? findRasterAsset(source,layer->content.assetId) : nullptr;
        if (!layer || !asset || !asset->scene3D || !sampleLayerAt(source,*item,frame).visible ||
            layer->properties.appearance.clippedToBelow || layer->properties.appearance.blendIf)
            return std::unexpected("Select a visible 3D layer that can be isolated from its backdrop");
        const auto& groups=source.relations.groups;
        auto parent=groups.groupOf(id);
        for (std::size_t depth=0;!parent.empty();++depth) {
            const auto* group=groups.find(parent);
            if (!group || !group->visible || depth>=groups.groups().size())
                return std::unexpected("The 3D layer or its parent group is hidden");
            parent=group->parentId;
        }
        const auto domain=canvasRegion(source);
        CanvasRegion region=domain;
        if (layer->properties.artboardId) {
            const auto* board=findArtboard(source,*layer->properties.artboardId);
            if (!board || !board->visible) return std::unexpected("The 3D artboard is hidden or unavailable");
            region=board->region;
        }
        const auto regionPixels=std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height);
        const auto previewPixels=std::uint64_t(asset->pixels.width)*std::uint64_t(asset->pixels.height);
        const bool tiled=selection_uses_tiled_storage(source.canvasMode,source.extent);
        const auto domainPixels=std::uint64_t(domain.extent.width)*std::uint64_t(domain.extent.height);
        if (!contains(domain,region) || regionPixels>maximum_pixels || previewPixels>maximum_pixels ||
            (!tiled && domainPixels>maximum_pixels) || previewPixels>maximum_bytes/sizeof(std::uint32_t))
            return std::unexpected("The 3D selection exceeds its canvas or memory budget");
        Scene3DPaintableSnapshot snapshot;
        snapshot.archive=asset->scene3D;snapshot.groups=groups;snapshot.domain=domain;snapshot.region=region;
        snapshot.frame=frame;snapshot.layer=std::string(id);snapshot.tiled=tiled;
        auto& copy=snapshot.document;
        copy.formatVersion={CurrentFormatMajor,CurrentFormatMinor};copy.extent=source.extent;
        copy.canvasMode=source.canvasMode;copy.infiniteCanvas=source.infiniteCanvas;copy.timeline=source.timeline;
        if (layer->properties.artboardId) copy.artboards.push_back(*findArtboard(source,*layer->properties.artboardId));
        // The original preview may itself be used as a mask. Give the
        // synthetic coverage a distinct ID so that reference stays unchanged.
        snapshot.asset="paintable-preview";
        for (std::uint64_t suffix=0;findAsset(source,snapshot.asset) || findAudioAsset(source,snapshot.asset);++suffix) {
            if (suffix==std::numeric_limits<std::uint64_t>::max()) return std::unexpected("Cannot allocate a preview identity");
            snapshot.asset="paintable-preview-"+std::to_string(suffix);
        }
        copy.assets.emplace_back(RasterAsset{snapshot.asset,makeRasterLayer(asset->pixels.width,asset->pixels.height,0)});
        copy.layers.emplace_back(*layer);
        std::get<StaticBitmapLayer>(copy.layers.front()).content.assetId=snapshot.asset;
        auto& appearance=layerProperties(copy.layers.front()).appearance;
        appearance.styles.effects.clear();appearance.filters.clear();appearance.filterMask.reset();appearance.fillOpacity=1;
        std::uint64_t bytes=previewPixels*sizeof(std::uint32_t);
        std::unordered_set<std::string> copied{snapshot.asset};
        const auto add=[&](const LayerMask& mask) {
            if (!copied.insert(mask.assetId).second) return;
            const auto* value=findAsset(source,mask.assetId);
            if (!value) throw std::invalid_argument("A 3D layer mask is unavailable");
            std::uint64_t cost=sizeof(Asset);
            if (cost>maximum_bytes) throw std::invalid_argument("A 3D layer mask exceeds its budget");
            if (const auto* raster=std::get_if<RasterAsset>(value)) {
                if (raster->pixels.pixels.size()>maximum_bytes/sizeof(std::uint32_t))
                    throw std::invalid_argument("A 3D layer mask exceeds its budget");
                if (raster->pixels.pixels.size()*sizeof(std::uint32_t)>maximum_bytes-cost)
                    throw std::invalid_argument("A 3D layer mask exceeds its budget");
                cost+=raster->pixels.pixels.size()*sizeof(std::uint32_t);
            } else if (const auto* vector=std::get_if<VectorAsset>(value)) {
                for (const auto& path:vector->paths) {
                    if (path.commands.size()>maximum_bytes/sizeof(PathCommand) ||
                        path.commands.size()*sizeof(PathCommand)>maximum_bytes-cost)
                        throw std::invalid_argument("A 3D vector mask exceeds its budget");
                    cost+=path.commands.size()*sizeof(PathCommand);
                }
                if (vector->shape) {
                    if (vector->shape->nodes.size()>maximum_bytes/sizeof(ShapeExpressionNode) ||
                        vector->shape->nodes.size()*sizeof(ShapeExpressionNode)>maximum_bytes-cost)
                        throw std::invalid_argument("A 3D vector mask exceeds its budget");
                    cost+=vector->shape->nodes.size()*sizeof(ShapeExpressionNode);
                }
            } else throw std::invalid_argument("A 3D layer mask has unsupported content");
            if (cost>maximum_bytes-bytes) throw std::invalid_argument("3D masks exceed the input budget");
            bytes+=cost;copy.assets.push_back(*value);
        };
        for (const auto* mask:{&appearance.rasterMask,&appearance.vectorMask}) if (*mask) add(**mask);
        for (const auto& entry:appearance.maskStack) add(entry.mask);
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        // Group vector data is retained in the same bounded snapshot as the
        // layer masks; a later worker cannot borrow the live document.
        for (const auto& group:groups.groups()) if (group.vectorMask) add(*group.vectorMask);
#endif
        return snapshot;
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DPaintableSelection,std::string> prepare_scene_3d_paintable(
        Scene3DPaintableSnapshot snapshot,const Scene3DPolicy& policy,TiledMaskLimits tileLimits,std::size_t maximum_pixels) {
    try {
        if (!snapshot.archive || !maximum_pixels || !policy.paintability.default_texture_width ||
            !policy.paintability.default_texture_height) return std::unexpected("Paintable-area policy is unavailable");
        auto archive=decode_scene_archive(*snapshot.archive,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
        if (!archive) return std::unexpected(archive.error());
        auto* raster=findRasterAsset(snapshot.document,snapshot.asset);
        if (!raster) return std::unexpected("The 3D preview is unavailable");
        const ii::render3d::Options options{std::uint32_t(raster->pixels.width),std::uint32_t(raster->pixels.height),
                                            policy.samples,policy.maximum_render_work};
        auto coverage=paintable_scene_3d({archive->state,policy.limits,archive->view.camera,archive->view.lights,
            archive->view.ambient,archive->view.background,options,false,policy.surface_maps},policy.paintability);
        if (!coverage) return std::unexpected(coverage.error());
        if (coverage->alpha.size()!=raster->pixels.pixels.size()) return std::unexpected("Invalid 3D coverage dimensions");
        for (std::size_t i=0;i<coverage->alpha.size();++i)
            raster->pixels.pixels[i]=(std::uint32_t(coverage->alpha[i])<<24)|0x00ffffffU;
        const FrameRenderTileRequest tile{snapshot.region,snapshot.region.extent,RasterSampling::Nearest};
        auto selected=renderFrameLayerTiles(snapshot.document,snapshot.frame,0,{tile});
        if (!selected.ok() || !selected.visible || selected.tiles.size()!=1)
            return std::unexpected(selected.message.empty() ? "Cannot map paintable areas to the canvas" : selected.message);
        selected.layerIndex=0;selected.artboardId.reset();selected.blendMode=RasterBlendMode::SourceOver;
        FrameLayerBatchRenderResult batch;batch.requests.push_back(tile);batch.groups=std::move(snapshot.groups);
        batch.layers.push_back(std::move(selected));
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        for (const auto& group:batch.groups.groups()) if (group.vectorMask) {
            const auto* vector=findVectorAsset(snapshot.document,group.vectorMask->assetId);
            if (!vector) return std::unexpected("A group vector mask is unavailable");
            if (std::ranges::find(batch.groupVectorMaskAssets,vector->id,&VectorAsset::id)==batch.groupVectorMaskAssets.end())
                batch.groupVectorMaskAssets.push_back(*vector);
        }
#endif
        auto composite=composeFrameLayers(batch);
        const auto count=std::uint64_t(snapshot.region.extent.width)*snapshot.region.extent.height;
        if (!composite.ok() || composite.tiles.size()!=1 || count>maximum_pixels ||
            composite.tiles.front().pixels.pixels.size()!=count)
            return std::unexpected("Cannot compose the paintable-area selection");
        RasterMask local{snapshot.region.extent,{}};local.alpha.reserve(std::size_t(count));
        for (const auto pixel:composite.tiles.front().pixels.pixels) local.alpha.push_back(std::uint8_t(pixel>>24));
        if (snapshot.tiled) {
            auto result=TiledMask::fromRaster(snapshot.domain,snapshot.region.origin,local,0,tileLimits);
            if (!result) return std::unexpected(result.error);
            return Scene3DPaintableSelection{std::nullopt,std::move(result.mask)};
        }
        const auto total=std::uint64_t(snapshot.domain.extent.width)*snapshot.domain.extent.height;
        if (total>maximum_pixels || total>std::numeric_limits<std::size_t>::max())
            return std::unexpected("The selection exceeds its dense-mask budget");
        RasterMask dense{snapshot.domain.extent,std::vector<std::uint8_t>(std::size_t(total),0)};
        const auto x=std::size_t(std::int64_t(snapshot.region.origin.x)-snapshot.domain.origin.x);
        const auto y=std::size_t(std::int64_t(snapshot.region.origin.y)-snapshot.domain.origin.y);
        for (std::size_t row=0;row<std::size_t(snapshot.region.extent.height);++row)
            std::copy_n(local.alpha.begin()+row*std::size_t(snapshot.region.extent.width),snapshot.region.extent.width,
                        dense.alpha.begin()+(y+row)*std::size_t(snapshot.domain.extent.width)+x);
        return Scene3DPaintableSelection{std::move(dense),std::nullopt};
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

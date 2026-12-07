#include "Scene3DExtrusionInput.h"
#include <Document/CanvasSampling.h>
#include <Render/FrameRenderer.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
bool valid_region(CanvasRegion region,std::size_t maximum) {
    return region.extent.width>0 && region.extent.height>0 && maximum &&
        std::uint64_t(region.extent.width)*region.extent.height<=maximum;
}
bool selection_valid(const Document& document,const RasterMask* dense,const TiledMask* tiled) {
    const auto domain=canvasRegion(document);
    return !(dense && tiled) && (!dense || (dense->extent==domain.extent &&
        dense->alpha.size()==std::uint64_t(domain.extent.width)*domain.extent.height)) &&
        (!tiled || tiled->domain()==domain);
}
std::uint8_t coverage(const Document& document,const RasterMask* dense,const TiledMask* tiled,double x,double y) {
    if(!dense && !tiled)return 255;
    const auto domain=canvasRegion(document);
    if(!std::isfinite(x)||!std::isfinite(y)||x<domain.origin.x||y<domain.origin.y||
       x>=double(domain.origin.x)+domain.extent.width||y>=double(domain.origin.y)+domain.extent.height)return 0;
    if(tiled) {
        if(x<std::numeric_limits<std::int32_t>::min()||y<std::numeric_limits<std::int32_t>::min()||
           x>=double(std::numeric_limits<std::int32_t>::max())+1||y>=double(std::numeric_limits<std::int32_t>::max())+1)return 0;
        return tiled->coverage(std::int32_t(std::floor(x)),std::int32_t(std::floor(y)));
    }
    const auto sx=std::size_t(std::floor(x-domain.origin.x)),sy=std::size_t(std::floor(y-domain.origin.y));
    return dense->alpha[sy*std::size_t(domain.extent.width)+sx];
}
std::uint32_t colored(std::uint32_t argb,std::uint8_t alpha) {
    const auto result=(unsigned(argb>>24)*unsigned(alpha)+127)/255;
    return result ? (argb&0xffffffU)|(std::uint32_t(result)<<24) : 0;
}
}

std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_layer(
    const Document& document,std::string_view id,FrameIndex frame,const RasterMask* dense,const TiledMask* tiled,
    std::size_t maximum_pixels) {
    try {
        const auto* item=findLayer(document,std::string(id));
        const auto* layer=item ? std::get_if<StaticBitmapLayer>(item) : nullptr;
        const auto* asset=layer ? findRasterAsset(document,layer->content.assetId) : nullptr;
        if(!asset || asset->scene3D || frame>=document.timeline.frameCount || !sampleLayerAt(document,*item,frame).visible ||
           asset->pixels.width<=0 || asset->pixels.height<=0 ||
           std::uint64_t(asset->pixels.width)*asset->pixels.height!=asset->pixels.pixels.size() ||
           asset->pixels.pixels.size()>maximum_pixels || !selection_valid(document,dense,tiled))
            return std::unexpected("Select one visible static raster layer within the extrusion budget");
        Scene3DExtrusionInput result{asset->pixels,{}};result.silhouette.reserve(result.pixels.pixels.size());
        const auto t=sampleLayerAt(document,*item,frame).transform;
        for(int y=0;y<result.pixels.height;++y)for(int x=0;x<result.pixels.width;++x) {
            auto& pixel=result.pixels.pixels[std::size_t(y)*result.pixels.width+x];
            const auto selected=coverage(document,dense,tiled,t.m11*(x+.5)+t.m21*(y+.5)+t.translationX,
                                                           t.m12*(x+.5)+t.m22*(y+.5)+t.translationY);
            const auto alpha=std::uint8_t((unsigned(pixel>>24)*selected+127)/255);
            pixel=alpha ? (pixel&0xffffffU)|(std::uint32_t(alpha)<<24) : 0;result.silhouette.push_back(alpha);
        }
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to capture the extrusion layer");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_composite(
    const Document& document,FrameIndex frame,const Scene3DLayerCapturePlan& plan,
    const RasterMask* dense,const TiledMask* tiled,std::size_t maximum_pixels)
{
    try {
        if (plan.layers.size()!=1 || !valid_region(plan.region,maximum_pixels) || !selection_valid(document,dense,tiled))
            return std::unexpected("Select one compatible layer within the extrusion budget");
        auto pixels=capture_scene_3d_layer_composite(document,frame,plan);
        if (!pixels) return std::unexpected(pixels.error());
        Scene3DExtrusionInput result{std::move(*pixels),{}};
        result.silhouette.reserve(result.pixels.pixels.size());
        for (int y=0;y<result.pixels.height;++y) for (int x=0;x<result.pixels.width;++x) {
            auto &pixel=result.pixels.pixels[std::size_t(y)*result.pixels.width+x];
            const auto selected=coverage(document,dense,tiled,double(plan.region.origin.x)+x+.5,
                                         double(plan.region.origin.y)+y+.5);
            const auto alpha=std::uint8_t((unsigned(pixel>>24)*selected+127)/255);
            pixel=alpha ? (pixel&0xffffffU)|(std::uint32_t(alpha)<<24) : 0;
            result.silhouette.push_back(alpha);
        }
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to capture the extrusion layer");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_selection(
    const Document& document,CanvasRegion region,const RasterMask* dense,const TiledMask* tiled,
    std::uint32_t argb,std::size_t maximum_pixels) {
    try {
        if(!valid_region(region,maximum_pixels) || (!dense && !tiled) || !selection_valid(document,dense,tiled))
            return std::unexpected("Make a selection within the extrusion budget first");
        Scene3DExtrusionInput result{makeRasterLayer(region.extent.width,region.extent.height,0),{}};
        result.silhouette.reserve(result.pixels.pixels.size());
        for(int y=0;y<region.extent.height;++y)for(int x=0;x<region.extent.width;++x) {
            const auto alpha=coverage(document,dense,tiled,double(region.origin.x)+x+.5,double(region.origin.y)+y+.5);
            result.silhouette.push_back(alpha);result.pixels.pixels[std::size_t(y)*region.extent.width+x]=colored(argb,alpha);
        }
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to capture the extrusion selection");}
}

std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_path(
    const Document& document,CanvasRegion region,std::uint32_t argb,std::size_t maximum_pixels,std::size_t maximum_work) {
    try {
        if(!valid_region(region,maximum_pixels) || !maximum_work || !document.workPathAssetId)
            return std::unexpected("Select a closed work path within the extrusion budget");
        const auto* original=findVectorAsset(document,*document.workPathAssetId);
        if(!original || original->paths.empty())return std::unexpected("The work path is unavailable");
        std::size_t commands=0;auto path=*original;
        for(auto& component:path.paths) {
            bool open=false,has_segment=false;
            for(const auto& command:component.commands) {
                if(commands>=maximum_work)return std::unexpected("The extrusion path exceeds its work budget");
                ++commands;
                if(std::holds_alternative<MoveTo>(command)) {
                    if(open)return std::unexpected("Extrusion requires closed work-path contours");
                    open=true;has_segment=false;
                } else if(std::holds_alternative<ClosePath>(command)) {
                    if(!open || !has_segment)return std::unexpected("Extrusion requires closed work-path contours");
                    open=false;
                } else {if(!open)return std::unexpected("Invalid work-path contour");has_segment=true;}
            }
            if(open)return std::unexpected("Extrusion requires closed work-path contours");
            component.fill=SolidPaint{0xffffffffU};component.stroke.reset();
        }
        if(!commands || std::uint64_t(region.extent.width)*region.extent.height>maximum_work/commands)
            return std::unexpected("The extrusion path exceeds its rasterization work budget");
        if(path.shape)path.shape->color=0xffffffffU;
        Document detached;detached.formatVersion=document.formatVersion;detached.extent=region.extent;
        auto transform=document.workPathTransform;
        transform.translationX+=double(document.workPathOrigin.x)-region.origin.x;
        transform.translationY+=double(document.workPathOrigin.y)-region.origin.y;
        detached.assets.emplace_back(std::move(path));
        LayerProperties properties{"extrusion-path-layer","Extrusion path"};properties.transform=transform;
        detached.layers.emplace_back(StaticVectorLayer{std::move(properties),StaticSource{original->id}});
        auto rendered=renderFrame(detached,0);
        if(!rendered.ok() || rendered.pixels.width!=region.extent.width || rendered.pixels.height!=region.extent.height)
            return std::unexpected(rendered.message.empty() ? "Cannot rasterize the extrusion path" : rendered.message);
        Scene3DExtrusionInput result{std::move(rendered.pixels),{}};result.silhouette.reserve(result.pixels.pixels.size());
        for(auto& pixel:result.pixels.pixels) {
            const auto alpha=std::uint8_t(pixel>>24);result.silhouette.push_back(alpha);pixel=colored(argb,alpha);
        }
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to capture the extrusion path");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

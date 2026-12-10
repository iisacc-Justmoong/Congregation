#include "Scene3DStroke.h"
#include <Document/CanvasSampling.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
std::optional<DocumentPoint> local(DocumentPoint point,const AffineTransform& t) {
    const double determinant=t.m11*t.m22-t.m12*t.m21;
    if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(determinant)||determinant==0)return {};
    const double x=point.x-t.translationX,y=point.y-t.translationY;
    DocumentPoint result{(t.m22*x-t.m21*y)/determinant,(-t.m12*x+t.m11*y)/determinant};
    if(!std::isfinite(result.x)||!std::isfinite(result.y))return {};
    return result;
}
bool inside(CanvasRegion region,double x,double y) {
    return region.extent.width>0 && region.extent.height>0 && x>=region.origin.x && y>=region.origin.y &&
        x<double(region.origin.x)+region.extent.width && y<double(region.origin.y)+region.extent.height;
}
}

std::expected<std::unique_ptr<Scene3DStroke>,std::string> begin_scene_3d_stroke(
    const Document& document,std::string_view selected,FrameIndex frame,
    std::shared_ptr<const RasterMask> selection,std::shared_ptr<const TiledMask> tiled,
    ::StrokePoint sample,BitmapBrush brush,std::size_t maximum_pixels) {
    try {
        const auto* item=findLayer(document,std::string(selected));
        const auto* layer=item ? std::get_if<StaticBitmapLayer>(item) : nullptr;
        const auto* asset=layer ? findRasterAsset(document,layer->content.assetId) : nullptr;
        if(!layer || !asset || !asset->scene3D || frame>=document.timeline.frameCount ||
           !sampleLayerAt(document,*item,frame).visible || assetReferences(document,asset->id).size()!=1)
            return std::unexpected("Select one visible independent 3D layer");
        const auto locks=document.relations.locks.effective(document,std::string(selected));
        if(hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency))
            return std::unexpected("Unlock the 3D layer before painting");
        const auto& groups=document.relations.groups;auto parent=groups.groupOf(selected);
        for(std::size_t depth=0;!parent.empty();++depth) {
            const auto* group=groups.find(parent);
            if(!group || !group->visible || depth>=groups.groups().size())
                return std::unexpected("The 3D layer or its parent group is hidden");
            parent=group->parentId;
        }
        const auto domain=canvasRegion(document);auto clip=domain;
        if(layer->properties.artboardId) {
            const auto* board=findArtboard(document,*layer->properties.artboardId);
            if(!board || !board->visible)return std::unexpected("The 3D artboard is unavailable");
            clip=board->region;
        }
        const auto width=asset->pixels.width,height=asset->pixels.height;
        const auto count=width>0 && height>0 ? std::uint64_t(width)*height : 0;
        if(!maximum_pixels || !count || count>maximum_pixels || count!=asset->pixels.pixels.size() ||
           (selection && tiled) || (selection && (selection->extent!=domain.extent ||
                selection->alpha.size()!=std::uint64_t(domain.extent.width)*domain.extent.height)) ||
           (tiled && tiled->domain()!=domain))
            return std::unexpected("The 3D brush or selection exceeds its bounds");
        const auto transform=sampleLayerAt(document,*item,frame).transform;
        const auto point=local(sample.position,transform);
        if(!point)return std::unexpected("Cannot paint through a degenerate layer transform");
        sample.position=*point;
        auto result=std::make_unique<Scene3DStroke>();result->transform=transform;
        result->domain=domain;result->clip=clip;result->selection=std::move(selection);result->tiled_selection=std::move(tiled);
        result->archive=asset->scene3D;result->layer=std::string(selected);result->asset=asset->id;result->frame=frame;
        result->erase=brush.eraser;
        // The scratch records source-over coverage even for an eraser. The
        // texture deposit applies destination-out later, after UV projection.
        if(brush.eraser) {
            brush.eraser=false;brush.argb=0xffffffffU;
            if(brush.engineState)brush.engineState->rasterizer.blendMode=RasterBlendMode::SourceOver;
        }
        result->scratch.extent={width,height};
        result->scratch.assets.emplace_back(RasterAsset{"stroke",makeRasterLayer(width,height,0)});
        result->scratch.layers.emplace_back(StaticBitmapLayer{{"stroke-layer","3D stroke"},StaticSource{"stroke"}});
        if(!result->editor.bind(result->scratch,"stroke") || !result->editor.setBrush(brush) ||
           !result->editor.beginStrokeInput(sample))return std::unexpected(result->editor.lastError());
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory for the 3D brush stroke");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<void,std::string> advance_scene_3d_stroke(Scene3DStroke& stroke,::StrokePoint sample,bool finish) {
    const auto point=local(sample.position,stroke.transform);
    if(!point)return std::unexpected("Cannot paint through a degenerate layer transform");
    sample.position=*point;
    if(!(finish ? stroke.editor.endStrokeInput(sample) : stroke.editor.continueStrokeInput(sample)))
        return std::unexpected(stroke.editor.lastError());
    return {};
}

std::expected<::RasterLayer,std::string> snapshot_scene_3d_stroke(const Scene3DStroke& stroke) {
    try {
        const auto* input=stroke.editor.pixels();
        if(!input)return std::unexpected("The 3D brush pixels are unavailable");
        auto result=*input;const auto& t=stroke.transform;
        for(int y=0;y<result.height;++y)for(int x=0;x<result.width;++x) {
            auto& pixel=result.pixels[std::size_t(y)*result.width+x];
            if(!(pixel>>24))continue;
            const double wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX;
            const double wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY;
            unsigned coverage=255;
            if(!std::isfinite(wx)||!std::isfinite(wy)||!inside(stroke.domain,wx,wy)||!inside(stroke.clip,wx,wy))coverage=0;
            else if(stroke.tiled_selection) {
                if(wx<std::numeric_limits<std::int32_t>::min() || wy<std::numeric_limits<std::int32_t>::min() ||
                   wx>=double(std::numeric_limits<std::int32_t>::max())+1 || wy>=double(std::numeric_limits<std::int32_t>::max())+1)
                    coverage=0;
                else coverage=stroke.tiled_selection->coverage(std::int32_t(std::floor(wx)),std::int32_t(std::floor(wy)));
            } else if(stroke.selection) {
                const auto sx=std::size_t(std::floor(wx-stroke.domain.origin.x));
                const auto sy=std::size_t(std::floor(wy-stroke.domain.origin.y));
                coverage=stroke.selection->alpha[sy*std::size_t(stroke.domain.extent.width)+sx];
            }
            const auto alpha=(unsigned(pixel>>24)*coverage+127)/255;
            pixel=alpha ? (pixel&0x00ffffffU)|(std::uint32_t(alpha)<<24) : 0;
        }
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to finish the 3D brush stroke");}
}
std::expected<::RasterLayer,std::string> finish_scene_3d_stroke(const Scene3DStroke& stroke) {
    if(stroke.editor.strokeActive())return std::unexpected("The 3D brush stroke has not finished");
    return snapshot_scene_3d_stroke(stroke);
}
} // namespace congregation::native

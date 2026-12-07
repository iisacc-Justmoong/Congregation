#include "Artwork.h"
#include "Shared/ScopeExit.h"
#include <Shared/Data.h>
#include <iiGraphicAdjust>
#include <algorithm>
#include <cmath>
#include <expected>
#include <limits>
#include <type_traits>
#include <unordered_set>

namespace congregation::native
{
using namespace iiSharedCanvas;
namespace
{
// Synchronous detached conversion. Color uses the SDK's normalized sRGB,
// straight-alpha contract; interpolation is performed in premultiplied form.
std::optional<RasterLayer> rectify(const RasterLayer& source,
                                   const iiGraphicAdjust::MeshQuad& quad,
                                   CanvasExtent output, std::string& error)
{
    auto image = iiGraphicAdjust::fromArgb32(source.width, source.height, source.pixels);
    if (!image) { error = std::string(image.error().message); return {}; }
    auto cropped = iiGraphicAdjust::perspectiveCrop(image->view(), quad, output.width, output.height,
                                                    iiGraphicAdjust::MeshInterpolation::Bilinear);
    if (!cropped) { error = std::string(cropped.error().message); return {}; }
    auto pixels = iiGraphicAdjust::toArgb32(cropped->view());
    if (!pixels) { error = std::string(pixels.error().message); return {}; }
    return RasterLayer{output.width, output.height, std::move(*pixels)};
}

// Produce an independent vector asset in the rectified canvas coordinates.
// A projective image of a polynomial Bezier is rational, so its exact shape
// cannot be represented by the document's polynomial path commands. Adaptive
// subdivision bounds the approximation by a quarter output pixel using the
// convex hull of same-sign homogeneous control points. A horizon crossing,
// degenerate map, or exhausted caller budget fails before the source changes.
std::expected<VectorAsset,std::string> rectify_work_path(
    const VectorAsset& source,CanvasOrigin origin,const AffineTransform& transform,
    const std::array<Point,4>& quad,CanvasRegion region,CanvasExtent output,
    std::string id,std::size_t maximum_commands)
{
    if (!maximum_commands || region.extent.width<=0 || region.extent.height<=0)
        return std::unexpected("Work path rectification has no available budget");
    // Solve source-to-unit-square homography with normalized source positions
    // and partial pivoting to keep large document origins out of the solve.
    double rows[8][9]{};
    constexpr double corners[4][2]={{0,0},{1,0},{1,1},{0,1}};
    for (int i=0;i<4;++i) {
        const double x=(quad[i].x-region.origin.x)/region.extent.width;
        const double y=(quad[i].y-region.origin.y)/region.extent.height;
        const double u=corners[i][0],v=corners[i][1];
        rows[2*i][0]=x;rows[2*i][1]=y;rows[2*i][2]=1;rows[2*i][6]=-u*x;rows[2*i][7]=-u*y;rows[2*i][8]=u;
        rows[2*i+1][3]=x;rows[2*i+1][4]=y;rows[2*i+1][5]=1;rows[2*i+1][6]=-v*x;rows[2*i+1][7]=-v*y;rows[2*i+1][8]=v;
    }
    for (int column=0;column<8;++column) {
        int pivot=column;
        for (int i=column+1;i<8;++i) if (std::abs(rows[i][column])>std::abs(rows[pivot][column])) pivot=i;
        if (!std::isfinite(rows[pivot][column]) || std::abs(rows[pivot][column])<1e-12)
            return std::unexpected("Cannot rectify a work path through a degenerate perspective");
        for (int j=column;j<9;++j) std::swap(rows[column][j],rows[pivot][j]);
        const auto divisor=rows[column][column];
        for (int j=column;j<9;++j) rows[column][j]/=divisor;
        for (int i=0;i<8;++i) if (i!=column) {
            const auto factor=rows[i][column];
            for (int j=column;j<9;++j) rows[i][j]-=factor*rows[column][j];
        }
    }
    std::array<double,8> h{};for(int i=0;i<8;++i) h[i]=rows[i][8];
    const auto world=[&](Point p) {
        return Point{transform.m11*p.x+transform.m21*p.y+transform.translationX+origin.x,
                     transform.m12*p.x+transform.m22*p.y+transform.translationY+origin.y};
    };
    const auto weight=[&](Point p) {
        const auto x=(p.x-region.origin.x)/region.extent.width,y=(p.y-region.origin.y)/region.extent.height;
        return h[6]*x+h[7]*y+1;
    };
    const auto project=[&](Point p)->std::optional<Point> {
        const auto x=(p.x-region.origin.x)/region.extent.width,y=(p.y-region.origin.y)/region.extent.height;
        const auto w=h[6]*x+h[7]*y+1;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
            std::abs(w)<=1e-12*(1+std::abs(h[6]*x)+std::abs(h[7]*y))) return std::nullopt;
        Point result{output.width*(h[0]*x+h[1]*y+h[2])/w,
                     output.height*(h[3]*x+h[4]*y+h[5])/w};
        if (!std::isfinite(result.x) || !std::isfinite(result.y)) return std::nullopt;
        return result;
    };
    const auto distance=[](Point p,Point a,Point b) {
        const auto dx=b.x-a.x,dy=b.y-a.y,length=dx*dx+dy*dy;
        const auto t=length>0 ? std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/length,0.,1.) : 0.;
        return std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dy);
    };
    auto result=source;result.id=std::move(id);result.viewport=output;
    std::size_t used=0;
    for (auto& path:result.paths) {
        auto commands=std::move(path.commands);path.commands.clear();
        Point current{},start{};bool open=false;
        const auto append=[&](PathCommand command) {
            if (used>=maximum_commands) return false;
            path.commands.push_back(std::move(command));++used;return true;
        };
        const auto flatten=[&](auto&& self,const std::array<Point,4>& points,int degree,int depth)->bool {
            const auto first=project(points[0]),last=project(points[degree]);
            if (!first || !last) return false;
            bool same_sign=true;const auto sign=std::signbit(weight(points[0]));
            for (int i=0;i<=degree;++i) {
                const auto w=weight(points[i]);
                if (!std::isfinite(w) || w==0 || std::signbit(w)!=sign) same_sign=false;
            }
            if (same_sign) {
                double deviation=0;
                for (int i=1;i<degree;++i) {
                    const auto control=project(points[i]);if (!control) return false;
                    deviation=std::max(deviation,distance(*control,*first,*last));
                }
                if (std::isfinite(deviation) && deviation<=.25) return append(LineTo{*last});
            }
            if (depth>=24) return false;
            std::array<Point,4> left{},right{},level=points;
            left[0]=level[0];right[degree]=level[degree];
            for (int n=1;n<=degree;++n) {
                for (int i=0;i<=degree-n;++i) level[i]={(level[i].x+level[i+1].x)/2,(level[i].y+level[i+1].y)/2};
                left[n]=level[0];right[degree-n]=level[degree-n];
            }
            return self(self,left,degree,depth+1) && self(self,right,degree,depth+1);
        };
        for (const auto& command:commands) {
            const bool ok=std::visit([&](const auto& item)->bool {
                using T=std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<T,MoveTo>) {
                    current=start=world(item.point);open=true;const auto p=project(current);
                    return p && append(MoveTo{*p});
                } else if constexpr (std::is_same_v<T,LineTo>) {
                    const auto end=world(item.point);if (!open) return false;
                    const auto ok=flatten(flatten,{current,end,{},{}},1,0);current=end;return ok;
                } else if constexpr (std::is_same_v<T,QuadraticTo>) {
                    const auto end=world(item.end);if (!open) return false;
                    const auto ok=flatten(flatten,{current,world(item.control),end,{}},2,0);current=end;return ok;
                } else if constexpr (std::is_same_v<T,CubicTo>) {
                    const auto end=world(item.end);if (!open) return false;
                    const auto ok=flatten(flatten,{current,world(item.control1),world(item.control2),end},3,0);current=end;return ok;
                } else {
                    if (!open) return false;
                    const auto a=weight(current),b=weight(start);
                    if (!project(current) || !project(start) || std::signbit(a)!=std::signbit(b)) return false;
                    current=start;open=false;return append(ClosePath{});
                }
            },command);
            if (!ok) return std::unexpected("Work path crosses the perspective horizon or exceeds its work budget");
        }
    }
    return result;
}
}
bool Artwork::perspective_crop(const std::array<Point,4>& points, CanvasExtent output, bool discard_replaced_assets)
{
    if (stroke_active()) return fail("Finish the current stroke before cropping");
    if (draft_.canvasMode != CanvasMode::Finite) return fail("Perspective crop requires a finite canvas");
    const auto source = draft_.extent;
    constexpr std::uint64_t maxImagePixels = 4ULL * 1024 * 1024;
    constexpr std::uint64_t maxOutputPixels = 16ULL * 1024 * 1024;
    if (source.width <= 0 || source.height <= 0 || output.width <= 0 || output.height <= 0 ||
        std::uint64_t(output.width) * output.height > maxImagePixels ||
        draft_.layers.size() > 64 || draft_.timeline.frameCount > 64 ||
        std::uint64_t(output.width) * output.height * draft_.layers.size() * draft_.timeline.frameCount > maxOutputPixels)
        return fail("Perspective crop exceeds the working budget");
    if (std::ranges::any_of(points,[&](const auto& p) {
            return !std::isfinite(p.x) || !std::isfinite(p.y) || p.x<0 || p.y<0 || p.x>source.width || p.y>source.height;
        })) return fail("Perspective crop requires a valid in-bounds quadrilateral");
    CanvasRegion region{{0,0},source};
    if(std::uint64_t(source.width)*source.height>maxImagePixels) {
        double left=source.width,top=source.height,right=0,bottom=0;
        for(const auto& p:points){left=std::min(left,p.x);top=std::min(top,p.y);right=std::max(right,p.x);bottom=std::max(bottom,p.y);}
        const int x=int(std::clamp(std::floor(left)-2.,0.,double(source.width)));
        const int y=int(std::clamp(std::floor(top)-2.,0.,double(source.height)));
        const int endX=int(std::clamp(std::ceil(right)+2.,0.,double(source.width)));
        const int endY=int(std::clamp(std::ceil(bottom)+2.,0.,double(source.height)));
        if(endX<=x || endY<=y || std::uint64_t(endX-x)*std::uint64_t(endY-y)>maxImagePixels)
            return fail("Perspective crop reference exceeds the working budget");
        region={{x,y},{endX-x,endY-y}};
    }
    if (!draft_.artboards.empty()) return fail("Perspective crop does not yet support artboards");
    for (const auto& layer : draft_.layers) {
        if (!std::holds_alternative<StaticBitmapLayer>(layer) && !std::holds_alternative<DynamicBitmapLayer>(layer) &&
            !std::holds_alternative<StaticVectorLayer>(layer) && !std::holds_alternative<DynamicVectorLayer>(layer))
            return fail("Perspective crop requires artwork layers");
        if (layerProperties(layer).blendMode == RasterBlendMode::Dissolve)
            return fail("Perspective crop does not yet support dissolve layers");
        const auto& filters=layerProperties(layer).appearance.filters;
        if(std::ranges::any_of(filters,[](const auto& filter){return filter.enabled && filter.opacity>0;})) {
            for(FrameIndex frame=0;frame<draft_.timeline.frameCount;++frame) {
                if(!layerExistsAt(draft_,layer,frame))continue;
                const auto* asset=resolveAssetAt(draft_,layer,frame);CanvasExtent extent{};
                if(const auto* raster=asset?std::get_if<RasterAsset>(asset):nullptr)extent={raster->pixels.width,raster->pixels.height};
                else if(const auto* vector=asset?std::get_if<VectorAsset>(asset):nullptr)extent=vector->viewport;
                else return fail("Cannot resolve a filtered crop layer");
                if(extent.width<=0||extent.height<=0||std::uint64_t(extent.width)*extent.height>maxImagePixels)
                    return fail("Filtered crop asset exceeds the working budget");
            }
        }
    }
    try {
        iiGraphicAdjust::MeshQuad quad{};
        for (std::size_t i=0;i<points.size();++i) quad[i] = {points[i].x-region.origin.x,points[i].y-region.origin.y};
        // Validate the quadrilateral even for an empty document before staging edits.
        iiGraphicAdjust::PerspectiveWarpOptions validation;
        const iiGraphicAdjust::MeshQuad destination{{{0,0},{double(output.width),0},
            {double(output.width),double(output.height)},{0,double(output.height)}}};
        validation.planes.push_back({quad,destination});
        const auto mapped = iiGraphicAdjust::mapPerspectiveWarpPoint(
            {region.extent.width/2.,region.extent.height/2.},validation);
        if (!mapped) return fail("Perspective crop requires a valid in-bounds quadrilateral");
        std::optional<VectorAsset> workPath;
        if (draft_.workPathAssetId) {
            const auto* sourcePath=findVectorAsset(draft_,*draft_.workPathAssetId);
            if (!sourcePath) return fail("The current work path is unavailable");
            const auto budget=std::min<std::uint64_t>(SerializationLimits{}.maximumTotalPathCommands,
                                                      history_budget_/sizeof(PathCommand));
            auto converted=rectify_work_path(*sourcePath,draft_.workPathOrigin,draft_.workPathTransform,
                                             points,region,output,uuid(),static_cast<std::size_t>(budget));
            if (!converted) return fail(converted.error());
            workPath=std::move(*converted);
        }
        std::unordered_set<std::string> replacedAssets;
        if (discard_replaced_assets)
            for (const auto& asset : draft_.assets)
                if (!assetReferences(draft_, assetId(asset)).empty()) replacedAssets.insert(assetId(asset));
        std::vector<Asset> assets;
        std::vector<Layer> layers;
        layers.reserve(draft_.layers.size());
        std::vector<Frame> frames;
        const auto frameCount = draft_.timeline.frameCount;
        if (frameCount > 1 && !draft_.layers.empty()) {
            frames.resize(frameCount);
            for (FrameIndex frame = 0; frame < frameCount; ++frame) frames[frame].index = frame;
        }
        for (std::size_t i=0;i<draft_.layers.size();++i) {
            auto properties = layerProperties(draft_.layers[i]);
            properties.transform = {};
            for (auto& key : properties.motion) {
                key.value.position={}; key.value.scale={1,1}; key.value.anchor={}; key.value.rotationDegrees=0;
            }
            properties.appearance.rasterMask.reset(); properties.appearance.vectorMask.reset();
            properties.appearance.filterMask.reset(); properties.appearance.filters.clear();
            properties.appearance.maskStack.clear(); properties.appearance.maskStackEnabled=true;
            KeyframedSource track;
            std::string firstAsset;
            for (FrameIndex frame=0;frame<draft_.timeline.frameCount;++frame) {
                RasterLayer pixels = makeRasterLayer(output.width,output.height,0);
                if (layerExistsAt(draft_,draft_.layers[i],frame)) {
                    auto& visibility = layerProperties(draft_.layers[i]).visible;
                    const bool wasVisible = visibility;
                    visibility = true;
                    const ScopeExit restoreVisibility([&] { visibility = wasVisible; });
                    auto rendered=renderFrameLayerTiles(draft_,frame,i,{{region,region.extent,RasterSampling::Nearest}});
                    if (!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size()!=1)
                        return fail(rendered.message.empty() ? "Cannot render a crop layer" : rendered.message);
                    std::string error;
                    auto result=rectify(rendered.tiles.front().pixels,quad,output,error);
                    if (!result) return fail(error.empty() ? "Cannot rectify the crop" : error);
                    pixels=std::move(*result);
                }
                auto id=uuid();
                if (frame==0) firstAsset=id;
                assets.emplace_back(RasterAsset{id,std::move(pixels)});
                if (frameCount>1) {
                    track.frameIndices.push_back(frame);
                    frames[frame].keyframes.push_back({properties.id,std::move(id)});
                }
            }
            if (frameCount==1) layers.emplace_back(StaticBitmapLayer{std::move(properties),StaticSource{std::move(firstAsset)}});
            else layers.emplace_back(DynamicBitmapLayer{std::move(properties),std::move(track)});
        }
        for (auto& frame : frames)
            std::ranges::sort(frame.keyframes, {}, &Keyframe::layerId);
        std::optional<SelectionTransition> selection;
        if (selection_) {
            RasterMask coverage;
            if(selection_->tiled) {
                if(selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),source}) return fail("Selection no longer matches the canvas");
                auto bounded=selection_->tiled->materialize(region);if(!bounded)return fail(bounded.error());coverage=std::move(*bounded);
            } else {
                if(!selection_->dense || selection_->dense->extent!=source || selection_->dense->alpha.size()!=std::size_t(source.width)*source.height)
                    return fail("Selection no longer matches the canvas");
                coverage={region.extent,std::vector<std::uint8_t>(std::size_t(region.extent.width)*region.extent.height)};
                for(int y=0;y<region.extent.height;++y)std::copy_n(selection_->dense->alpha.begin()+std::size_t(region.origin.y+y)*source.width+region.origin.x,
                    region.extent.width,coverage.alpha.begin()+std::size_t(y)*region.extent.width);
            }
            RasterLayer mask = makeRasterLayer(region.extent.width,region.extent.height,0);
            for(std::size_t i=0;i<mask.pixels.size();++i) mask.pixels[i]=(std::uint32_t(coverage.alpha[i])<<24)|0x00ffffffU;
            std::string error;auto converted=rectify(mask,quad,output,error);
            if (!converted) return fail(error.empty()?"Cannot rectify the selection":error);
            auto updated=std::make_shared<RasterMask>();updated->extent=output;updated->alpha.resize(converted->pixels.size());
            for(std::size_t i=0;i<updated->alpha.size();++i) updated->alpha[i]=std::uint8_t(converted->pixels[i]>>24);
            selection=SelectionTransition{selection_,std::make_shared<SelectionValue>(SelectionValue{std::move(updated),{}})};
        }
        draft_.assets.reserve(draft_.assets.size()+assets.size()+std::size_t(workPath.has_value()));
        draft_.extent = output;
        draft_.layers = std::move(layers);
        draft_.frames = std::move(frames);
        std::ranges::move(assets, std::back_inserter(draft_.assets));
        if (workPath) {
            draft_.workPathAssetId=workPath->id;draft_.workPathOrigin={};draft_.workPathTransform={};
            draft_.assets.emplace_back(std::move(*workPath));
        }
        if (discard_replaced_assets)
            std::erase_if(draft_.assets, [&](const Asset& asset) {
                return replacedAssets.contains(assetId(asset)) && assetReferences(draft_, assetId(asset)).empty();
            });
        return commit(selected_, std::move(selection), {DocumentChangeKind::structure});
    } catch(const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory for perspective crop");}
}
} // namespace congregation::native

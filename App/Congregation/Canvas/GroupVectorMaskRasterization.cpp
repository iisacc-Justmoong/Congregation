#include "GroupVectorMaskRasterization.h"
#include "VectorMaskRasterization.h"

#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// Bounds enclose every coordinate where an operand can differ from its
// outside value. The guard includes interpolation around the authored domain.
struct Bounds final {double left,top,right,bottom;};

std::optional<Bounds> mapped_bounds(const AffineTransform& t,double left,double top,double right,double bottom)
{
    const auto determinant=t.m11*t.m22-t.m12*t.m21;
    if (!std::isfinite(t.m11) || !std::isfinite(t.m12) || !std::isfinite(t.m21) ||
        !std::isfinite(t.m22) || !std::isfinite(t.translationX) || !std::isfinite(t.translationY) ||
        !std::isfinite(determinant) || determinant==0) return std::nullopt;
    const std::array<Point,4> points{{{left,top},{right,top},{left,bottom},{right,bottom}}};
    Bounds out{std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),
               -std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()};
    for (const auto point:points) {
        const double x=t.m11*point.x+t.m21*point.y+t.translationX;
        const double y=t.m12*point.x+t.m22*point.y+t.translationY;
        if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
        out.left=std::min(out.left,x);out.top=std::min(out.top,y);
        out.right=std::max(out.right,x);out.bottom=std::max(out.bottom,y);
    }
    out.left-=2;out.top-=2;out.right+=2;out.bottom+=2;
    return out;
}

// Convert finite transformed bounds into a representable half-open region.
// Failure never truncates an off-canvas mask or changes caller-owned data.
std::optional<CanvasRegion> region_for(Bounds bounds)
{
    const auto left=std::floor(bounds.left),top=std::floor(bounds.top);
    const auto right=std::ceil(bounds.right),bottom=std::ceil(bounds.bottom);
    constexpr auto low=double(std::numeric_limits<std::int32_t>::min());
    constexpr auto high=double(std::numeric_limits<std::int32_t>::max());
    if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom) ||
        left<low || top<low || right>high || bottom>high || right<=left || bottom<=top ||
        right-left>high || bottom-top>high) return std::nullopt;
    return CanvasRegion{{std::int32_t(left),std::int32_t(top)},
                        {std::int32_t(right-left),std::int32_t(bottom-top)}};
}

// The SDK's nearest group-mask sample: the immutable sparse coverage is read
// in its own coordinates, then inversion and density are applied. The caller
// has already validated the transform and retains ownership of the mask.
double group_coverage(const LayerGroupMask& mask,double x,double y) noexcept
{
    const auto& t=mask.transform;
    const auto determinant=t.m11*t.m22-t.m12*t.m21;
    const auto dx=x-t.translationX,dy=y-t.translationY;
    const auto px=std::floor((t.m22*dx-t.m21*dy)/determinant);
    const auto py=std::floor((-t.m12*dx+t.m11*dy)/determinant);
    double coverage=0;
    if (std::isfinite(px) && std::isfinite(py) &&
        px>=std::numeric_limits<std::int32_t>::min() && px<=std::numeric_limits<std::int32_t>::max() &&
        py>=std::numeric_limits<std::int32_t>::min() && py<=std::numeric_limits<std::int32_t>::max())
        coverage=double(mask.coverage->coverage(std::int32_t(px),std::int32_t(py)))/255.0;
    if (mask.inverted) coverage=1-coverage;
    return std::clamp(1-mask.density+mask.density*coverage,0.0,1.0);
}
} // namespace

std::expected<iiSharedCanvas::LayerGroupMask,std::string>
prepare_group_vector_mask_rasterization(const GroupVectorMaskRasterizationRequest& request)
{
    using namespace iiSharedCanvas;
    try {
        const auto& vector=request.vector_mask;
        const auto& asset=request.source;
        const auto* existing=request.existing_mask;
        const auto unit=[](double value){return std::isfinite(value) && value>=0 && value<=1;};
        if (asset.id.empty() || vector.assetId!=asset.id || vector.linkedToLayer ||
            asset.viewport.width<=0 || asset.viewport.height<=0 || !unit(vector.density) ||
            !unit(vector.outsideCoverage) || !std::isfinite(vector.featherRadius) ||
            vector.featherRadius<0 || vector.featherRadius>128 ||
            static_cast<unsigned>(vector.channel)>static_cast<unsigned>(MaskChannel::Alpha))
            return std::unexpected("The group vector mask is invalid");
        if (existing && (!existing->coverage || !*existing->coverage || !unit(existing->density)))
            return std::unexpected("The existing group mask is invalid");
        if (existing && (!existing->enabled || !vector.enabled))
            return std::unexpected("Enable both group masks before combining their raster coverage");
        if (!existing && vector.outsideCoverage!=0 && vector.outsideCoverage!=1)
            return std::unexpected("This vector mask has an outside coverage a group raster mask cannot retain");
        if (!request.maximum_pixels || request.maximum_work<2 || !request.maximum_history_bytes)
            return std::unexpected("Group mask rasterization requires nonzero resource limits");

        const auto padding=std::int32_t(std::ceil(vector.featherRadius*3));
        auto vector_bounds=mapped_bounds(vector.transform,-double(padding),-double(padding),
                                        double(asset.viewport.width)+padding,double(asset.viewport.height)+padding);
        if (!vector_bounds) return std::unexpected("The group vector mask transform is invalid");
        std::optional<Bounds> existing_bounds;
        if (existing) {
            if (const auto region=existing->coverage->nonzeroBounds()) {
                const auto& o=region->origin;const auto& e=region->extent;
                existing_bounds=mapped_bounds(existing->transform,o.x,o.y,
                    double(o.x)+e.width,double(o.y)+e.height);
                if (!existing_bounds) return std::unexpected("The existing group mask transform is invalid");
            } else if (!mapped_bounds(existing->transform,0,0,1,1))
                return std::unexpected("The existing group mask transform is invalid");
        }

        // When an operand is zero outside its support, the intersection is
        // zero there too. Otherwise retain both finite footprints, including
        // authored coverage outside the document's current canvas.
        const double raster_outside=existing ? (existing->inverted ? 1.0 : 1.0-existing->density) : 1.0;
        const double vector_outside=existing ? 1.0-vector.density+vector.density*
            (vector.inverted ? 1.0-vector.outsideCoverage : vector.outsideCoverage) : vector.outsideCoverage;
        const double outside=std::clamp(raster_outside*vector_outside,0.0,1.0);
        Bounds bounds=*vector_bounds;
        bool empty=false;
        if (existing && raster_outside==0) {
            if (!existing_bounds) empty=true;
            else if (vector_outside==0) {
                bounds={std::max(existing_bounds->left,bounds.left),std::max(existing_bounds->top,bounds.top),
                        std::min(existing_bounds->right,bounds.right),std::min(existing_bounds->bottom,bounds.bottom)};
                empty=bounds.right<=bounds.left || bounds.bottom<=bounds.top;
            } else bounds=*existing_bounds;
        } else if (existing && vector_outside!=0 && existing_bounds) {
            bounds={std::min(existing_bounds->left,bounds.left),std::min(existing_bounds->top,bounds.top),
                    std::max(existing_bounds->right,bounds.right),std::max(existing_bounds->bottom,bounds.bottom)};
        }
        auto region=empty ? std::optional<CanvasRegion>{CanvasRegion{{0,0},{1,1}}} : region_for(bounds);
        if (!region) return std::unexpected("Group mask rasterization exceeds coordinate limits");
        const auto width=std::size_t(region->extent.width),height=std::size_t(region->extent.height);
        if (height>request.maximum_pixels/width || height>request.maximum_history_bytes/width ||
            width*height>request.maximum_history_bytes/2)
            return std::unexpected("Group mask rasterization exceeds the pixel or history budget");
        const auto count=width*height;

        // Reuse the same vector rasterization as individual layer masks. Its
        // bounded preparation returns opaque-white coverage on the native grid.
        // Reserve half the explicit work allowance for later feather sampling.
        auto native=[&]() -> std::expected<::RasterLayer,std::string> {
            Document source;source.extent=asset.viewport;source.assets.emplace_back(asset);
            LayerProperties properties{"group-vector-source","Group Vector Mask"};
            properties.appearance.vectorMask=vector;
            source.layers.emplace_back(StaticVectorLayer{std::move(properties),StaticSource{asset.id}});
            const std::vector<std::string> ids{"group-vector-source"};
            auto prepared=prepare_vector_mask_rasterization({source,ids,request.maximum_pixels,
                std::size_t(std::min<std::uint64_t>(request.maximum_work/2,std::numeric_limits<std::size_t>::max())),
                request.maximum_history_bytes});
            if (!prepared || prepared->size()!=1)
                return std::unexpected(prepared ? "Cannot rasterize group vector geometry" : prepared.error());
            return std::move(prepared->front().pixels);
        }();
        if (!native) return std::unexpected(native.error());

        // The SDK's coverage query performs the same feathering, outside,
        // inversion and affine sampling as its group compositor and reports
        // exact work used. The synthetic document owns only the detached mask.
        Document source;source.extent={1,1};
        source.assets.emplace_back(RasterAsset{"group-mask-pixels",std::move(*native)});
        source.assets.emplace_back(RasterAsset{"group-mask-content",makeRasterLayer(1,1,0xffffffffU)});
        auto sample=vector;sample.assetId="group-mask-pixels";sample.linkedToLayer=false;sample.enabled=true;
        if (!existing) {sample.inverted=false;sample.density=1;}
        LayerProperties properties{"group-mask-sample","Group Mask"};properties.appearance.rasterMask=std::move(sample);
        source.layers.emplace_back(StaticBitmapLayer{std::move(properties),StaticSource{"group-mask-content"}});
        RasterMask raster{region->extent,std::vector<std::uint8_t>(count)};
        std::uint64_t remaining_work=request.maximum_work-request.maximum_work/2;
        constexpr std::int32_t side=256;
        for (std::int32_t y=0;y<region->extent.height;) {
            const auto tile_height=std::min(side,region->extent.height-y);
            for (std::int32_t x=0;x<region->extent.width;) {
                const auto tile_width=std::min(side,region->extent.width-x);
                const CanvasRegion tile{{std::int32_t(std::int64_t(region->origin.x)+x),
                                         std::int32_t(std::int64_t(region->origin.y)+y)},
                                        {tile_width,tile_height}};
                auto sampled=renderRasterMaskCoverageRegion(source,"group-mask-sample",0,tile,
                    std::size_t(tile_width)*tile_height,remaining_work);
                if (!sampled.ok() || sampled.workUnits>remaining_work)
                    return std::unexpected(sampled.message.empty()?"Cannot sample group mask coverage":sampled.message);
                remaining_work-=sampled.workUnits;
                for (std::int32_t row=0;row<tile_height;++row)
                    for (std::int32_t column=0;column<tile_width;++column) {
                        const auto index=std::size_t(row)*tile_width+column;
                        auto coverage=sampled.coverage[index];
                        if (existing) coverage*=group_coverage(*existing,double(tile.origin.x)+column+.5,
                                                               double(tile.origin.y)+row+.5);
                        const auto alpha=std::uint8_t(std::lround(std::clamp(coverage,0.0,1.0)*255));
                        std::uint8_t value=alpha;
                        if (!existing) {
                            if (vector.outsideCoverage==1) value=std::uint8_t(255-alpha);
                        } else if (outside==1) value=std::uint8_t(255-alpha);
                        else {
                            const double effective=double(alpha)/255.0;
                            if (effective+0.5/255.0<outside)
                                return std::unexpected("The combined outside coverage cannot be represented by one group mask");
                            value=std::uint8_t(std::lround(std::clamp((effective-outside)/(1-outside),0.0,1.0)*255));
                        }
                        raster.alpha[std::size_t(y+row)*width+std::size_t(x+column)]=value;
                    }
                x+=tile_width;
            }
            y+=tile_height;
        }
        TiledMaskLimits limits;limits.maximumDenseBytes=std::min(limits.maximumDenseBytes,request.maximum_history_bytes/2);
        auto coverage=TiledMask::fromRaster(*region,region->origin,raster,0,limits);
        if (!coverage) return std::unexpected(coverage.error);
        LayerGroupMask result;result.coverage=std::make_shared<const TiledMask>(std::move(coverage.mask));
        if (!existing) {
            result.enabled=vector.enabled;result.inverted=vector.inverted!=(vector.outsideCoverage==1);
            result.density=vector.density;
        } else {
            result.inverted=outside==1;result.density=outside==1 ? 1 : 1-outside;
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to rasterize the group vector mask");
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
#endif

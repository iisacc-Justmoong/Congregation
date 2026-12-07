#include "LayerContentGeometry.h"

#include <Document/CanvasSampling.h>
#include <Document/TransparentBoundsScanner.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <ranges>
#include <type_traits>

namespace congregation::native {
using namespace iiSharedCanvas;
using Bounds = LayerContentBounds;
// Accumulate one affine-transformed, half-open local rectangle. Coordinates
// are bounded to the SDK's finite integer canvas domain before publication.
bool include_world_rectangle(Bounds& bounds, const AffineTransform& transform,
                       double left, double top, double right, double bottom)
{
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {right, bottom}, {left, bottom}}};
    constexpr double coordinate_limit = 2147483647.0;
    for (const auto point : corners) {
        const double x = transform.m11 * point.x + transform.m21 * point.y + transform.translationX;
        const double y = transform.m12 * point.x + transform.m22 * point.y + transform.translationY;
        if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > coordinate_limit || std::abs(y) > coordinate_limit)
            return false;
        if (!bounds.any) bounds = {true, x, y, x, y};
        else {
            bounds.left = std::min(bounds.left, x); bounds.right = std::max(bounds.right, x);
            bounds.top = std::min(bounds.top, y); bounds.bottom = std::max(bounds.bottom, y);
        }
    }
    return true;
}

// Borrowed bitmap storage is never changed. Transparent RGB does not enlarge
// the target bounds, and a shared budget limits work across all layers.
static bool include_raster(Bounds& bounds, const ::RasterLayer& pixels, const AffineTransform& transform,
                    std::int64_t origin_x, std::int64_t origin_y, std::uint64_t& remaining
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                    ,const NativeRasterColor* native=nullptr,const DocumentColorEncoding* encoding=nullptr
#endif
                    )
{
    if (pixels.width <= 0 || pixels.height <= 0) return false;
    const auto count = std::uint64_t(pixels.width) * std::uint64_t(pixels.height);
    if (count > remaining || pixels.pixels.size() != count) return false;
    remaining -= count;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    unsigned width=0,channels=0;std::size_t stride=0;
    if (native) {
        if (!encoding) return false;
        width=encoding->depth==DocumentSampleDepth::U8 ? 1U : encoding->depth==DocumentSampleDepth::U16 ? 2U :
              encoding->depth==DocumentSampleDepth::F32 ? 4U : 0U;
        channels=documentColorChannels(*encoding);
        stride=std::size_t(channels+unsigned(native->alpha))*width;
        if (!stride || count>std::numeric_limits<std::size_t>::max()/stride || native->samples.size()!=count*stride) return false;
        if (!native->alpha) return include_world_rectangle(bounds,transform,double(origin_x),double(origin_y),
            double(origin_x)+pixels.width,double(origin_y)+pixels.height);
    }
#endif
    // For an axis-aligned transform the SDK's alpha scan gives an exact
    // bounding rectangle, avoiding four affine evaluations for every opaque
    // pixel on the common path. General affine transforms retain the exact
    // per-pixel path below because an enclosing rectangle could overestimate.
    if (transform.m12 == 0 && transform.m21 == 0
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        && !native
#endif
        ) {
        const auto scanned = TransparentBoundsScanner{}(pixels, {}, 0, static_cast<std::size_t>(count));
        if (!scanned.ok()) return false;
        if (!scanned.bounds) return true;
        const auto& region = *scanned.bounds;
        const double left = double(origin_x) + region.origin.x;
        const double top = double(origin_y) + region.origin.y;
        return include_world_rectangle(bounds, transform, left, top,
                                       left + region.extent.width, top + region.extent.height);
    }
    for (int y = 0; y < pixels.height; ++y) {
        for (int x = 0; x < pixels.width; ++x) {
            const auto index=std::size_t(y)*pixels.width+x;
            bool occupied=(pixels.pixels[index]>>24)!=0;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (native) {
                const auto* sample=native->samples.data()+index*stride+std::size_t(channels)*width;
                std::uint32_t bits=0;for (unsigned byte=0;byte<width;++byte) bits|=std::uint32_t(sample[byte])<<(8*byte);
                occupied=width==4 ? (bits&0x7fffffffU)!=0 : bits!=0;
            }
#endif
            if (!occupied) continue;
            const double px = double(origin_x + x), py = double(origin_y + y);
            if (!include_world_rectangle(bounds, transform, px, py, px + 1, py + 1)) return false;
        }
    }
    return true;
}

// Each Bezier segment is contained by its control-point hull. Shape boolean
// operands retain conservative bounds through their explicit transform tree;
// no path or source document is mutated or retained.
std::expected<LayerContentBounds,std::string> vector_content_bounds(const VectorAsset& vector,std::uint64_t& remaining)
{
    const auto include=[](Bounds& bounds,Point p) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
        if (!bounds.any) bounds={true,p.x,p.y,p.x,p.y};
        else {bounds.left=std::min(bounds.left,p.x);bounds.top=std::min(bounds.top,p.y);
              bounds.right=std::max(bounds.right,p.x);bounds.bottom=std::max(bounds.bottom,p.y);}
        return true;
    };
    const auto pathBounds=[&](const VectorPath& path,bool shape)->std::expected<Bounds,std::string> {
        if (path.commands.size()>remaining) return std::unexpected("Vector bounds exceed the command budget");
        remaining-=path.commands.size();
        Bounds result;
        const bool fill=shape || (path.fill && (path.fill->argb>>24));
        const bool stroke=!shape && path.stroke && (path.stroke->paint.argb>>24) && path.stroke->width>0;
        if (!fill && !stroke) return result;
        for (const auto& command:path.commands) {
            const bool valid=std::visit([&](const auto& value) {
                using T=std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T,MoveTo> || std::is_same_v<T,LineTo>) return include(result,value.point);
                else if constexpr (std::is_same_v<T,QuadraticTo>) return include(result,value.control)&&include(result,value.end);
                else if constexpr (std::is_same_v<T,CubicTo>) return include(result,value.control1)&&include(result,value.control2)&&include(result,value.end);
                else return true;
            },command);
            if (!valid) return std::unexpected("Vector path coordinates are invalid");
        }
        if (stroke && result.any) {
            const auto radius=path.stroke->width*.5;
            if (!std::isfinite(radius)) return std::unexpected("Vector stroke is invalid");
            result.left-=radius;result.top-=radius;result.right+=radius;result.bottom+=radius;
        }
        return result;
    };
    const auto unite=[](Bounds& a,const Bounds& b) {
        if (!b.any) return;
        if (!a.any) a=b;
        else {a.left=std::min(a.left,b.left);a.top=std::min(a.top,b.top);
              a.right=std::max(a.right,b.right);a.bottom=std::max(a.bottom,b.bottom);}
    };
    if (!vector.shape) {
        Bounds result;
        for (const auto& path:vector.paths) {
            auto next=pathBounds(path,false);if (!next) return std::unexpected(next.error());unite(result,*next);
        }
        return result;
    }
    if (!(vector.shape->color>>24)) return Bounds{};
    if (vector.shape->nodes.size()>remaining || vector.shape->nodes.empty() ||
        vector.shape->root>=vector.shape->nodes.size()) return std::unexpected("Invalid or excessive shape expression");
    remaining-=vector.shape->nodes.size();
    std::vector<Bounds> nodes;nodes.reserve(vector.shape->nodes.size());
    for (const auto& node:vector.shape->nodes) {
        Bounds next;
        if (node.kind==ShapeExpressionKind::Path) {
            if (node.first>=vector.paths.size()) return std::unexpected("Shape path is unavailable");
            auto path=pathBounds(vector.paths[node.first],true);if (!path) return std::unexpected(path.error());next=*path;
        } else {
            if (node.first>=nodes.size()) return std::unexpected("Invalid shape expression ordering");
            next=nodes[node.first];
            if (node.kind==ShapeExpressionKind::Transform) {
                Bounds transformed;
                if (next.any && !include_world_rectangle(transformed,node.transform,next.left,next.top,next.right,next.bottom))
                    return std::unexpected("Shape transform bounds are invalid");
                next=transformed;
            } else {
                if (node.second>=nodes.size()) return std::unexpected("Invalid shape expression ordering");
                const auto& other=nodes[node.second];
                if (node.kind==ShapeExpressionKind::Union || node.kind==ShapeExpressionKind::ExclusiveOr) unite(next,other);
                else if (node.kind==ShapeExpressionKind::Intersect) {
                    if (!next.any || !other.any) next={};
                    else {
                        next.left=std::max(next.left,other.left);next.top=std::max(next.top,other.top);
                        next.right=std::min(next.right,other.right);next.bottom=std::min(next.bottom,other.bottom);
                        if (next.right<next.left || next.bottom<next.top) next={};
                    }
                } else if (node.kind!=ShapeExpressionKind::Subtract) return std::unexpected("Unknown shape expression operation");
            }
        }
        nodes.push_back(next);
    }
    return nodes[vector.shape->root];
}

static bool include_vector(Bounds& bounds,const VectorAsset& vector,const AffineTransform& transform,std::uint64_t& remaining)
{
    const auto local=vector_content_bounds(vector,remaining);
    return local && (!local->any || include_world_rectangle(bounds,transform,local->left,local->top,local->right,local->bottom));
}

// Validate an affine before use; singular or nonfinite coordinates cannot
// preserve image contents under an inverse raster sampling operation.
bool valid_layer_affine(const AffineTransform& t) noexcept
{
    const auto determinant = t.m11 * t.m22 - t.m12 * t.m21;
    return std::isfinite(t.m11) && std::isfinite(t.m12) && std::isfinite(t.m21) &&
        std::isfinite(t.m22) && std::isfinite(t.translationX) && std::isfinite(t.translationY) &&
        std::isfinite(determinant) && determinant != 0;
}

// The selected asset and transform are borrowed only until return. Both the
// static and frame-sampled paths share this bounded, value-only calculation.
static std::expected<LayerContentBounds, std::string>
measure_asset_content(const Document& document, const Asset& asset,
                      const AffineTransform& transform, std::uint64_t& remaining)
{
    LayerContentBounds bounds;
    bool valid = false;
    if (const auto* raster = std::get_if<RasterAsset>(&asset)) {
        valid = include_raster(bounds, raster->pixels, transform, 0, 0, remaining
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            ,raster->nativeColor.get(),document.colorEncoding ? &*document.colorEncoding : nullptr
#endif
            );
    } else if (const auto* tiled = std::get_if<ChunkedRasterAsset>(&asset)) {
        const auto size = document.infiniteCanvas.chunkSize;
        if (size > 0 && size <= 4096 && tiled->chunks.size() <= 65536) {
            valid = true;
            for (const auto& chunk : tiled->chunks) {
                if (chunk.pixels.width != size || chunk.pixels.height != size ||
                    !include_raster(bounds, chunk.pixels, transform,
                                    std::int64_t(chunk.column) * size,
                                    std::int64_t(chunk.row) * size, remaining)) {
                    valid = false; break;
                }
            }
        }
    } else if (const auto* vector = std::get_if<VectorAsset>(&asset)) {
        valid = include_vector(bounds, *vector, transform,remaining);
    } else if (const auto* fill = std::get_if<FillLayerContent>(&asset)) {
        valid=fill->extent.width>0 && fill->extent.height>0 &&
            include_world_rectangle(bounds,transform,0,0,fill->extent.width,fill->extent.height);
    } else if (const auto* adjustment = std::get_if<AdjustmentLayerContent>(&asset)) {
        valid=adjustment->extent.width>0 && adjustment->extent.height>0 &&
            include_world_rectangle(bounds,transform,0,0,adjustment->extent.width,adjustment->extent.height);
    }
    if (!valid) return std::unexpected("Cannot determine content bounds or exceeds its work budget");
    return bounds;
}

// Extend world bounds by the same conservative style halo used by rendering.
// Filter output remains inside its source extent and does not add a halo.
static bool include_style_halo(Bounds& bounds,const LayerProperties& properties)
{
    if (!bounds.any) return true;
    double x=0,y=0;
    for (const auto& effect:properties.appearance.styles.effects) if (effect.enabled) {
        x=std::max(x,3*effect.radius+std::abs(effect.offsetX)+2);
        y=std::max(y,3*effect.radius+std::abs(effect.offsetY)+2);
    }
    bounds.left-=x;bounds.right+=x;bounds.top-=y;bounds.bottom+=y;
    constexpr double limit=2147483647.0;
    return std::isfinite(bounds.left) && std::isfinite(bounds.right) && std::isfinite(bounds.top) && std::isfinite(bounds.bottom) &&
        std::abs(bounds.left)<=limit && std::abs(bounds.right)<=limit && std::abs(bounds.top)<=limit && std::abs(bounds.bottom)<=limit;
}

std::expected<LayerContentBounds, std::string>
measure_layer_content(const Document& document, const Layer& layer, FrameIndex frame,
                      std::uint64_t& remaining)
{
    if (layerRole(layer) != LayerRole::Artwork)
        return std::unexpected("A selected artwork layer no longer exists");
    const auto& properties = layerProperties(layer);
    const auto sampled=sampleLayerAt(document,layer,frame);
    if (!valid_layer_affine(sampled.transform)) return std::unexpected("The sampled layer transform is invalid");
    if (const auto* video=std::get_if<VideoLayer>(&layer)) {
        const auto* pixels=resolveVideoFrameAt(document,*video,frame);
        if (!pixels) return LayerContentBounds{};
        LayerContentBounds bounds;
        if (!include_raster(bounds,*pixels,sampled.transform,0,0,remaining) || !include_style_halo(bounds,properties))
            return std::unexpected("Cannot determine video frame bounds or exceeds its work budget");
        return bounds;
    }
    const auto* asset = resolveAssetAt(document, layer, frame);
    if (!asset) return LayerContentBounds{};
    auto bounds=measure_asset_content(document,*asset,sampled.transform,remaining);
    if (!bounds || !include_style_halo(*bounds,properties)) return std::unexpected("Cannot determine layer content bounds");
    return bounds;
}

std::expected<LayerContentBounds, std::string>
measure_snap_layer_content(const Document& document, const Layer& layer, FrameIndex frame,
                           std::uint64_t& remaining)
{
    if (layerRole(layer) != LayerRole::Artwork ||
        (!std::holds_alternative<StaticBitmapLayer>(layer) &&
         !std::holds_alternative<StaticVectorLayer>(layer) &&
         !std::holds_alternative<DynamicBitmapLayer>(layer) &&
         !std::holds_alternative<DynamicVectorLayer>(layer) &&
         !std::holds_alternative<VideoLayer>(layer)))
        return std::unexpected("Snap bounds require a supported bitmap or vector layer");
    const auto& properties = layerProperties(layer);
    if (properties.artboardId) return std::unexpected("Snap bounds cannot yet resolve artboard clipping");
    const auto sampled = sampleLayerAt(document, layer, frame);
    if (!valid_layer_affine(sampled.transform)) return std::unexpected("The sampled layer transform is invalid");
    if (const auto* video=std::get_if<VideoLayer>(&layer)) {
        const auto* pixels=resolveVideoFrameAt(document,*video,frame);
        if (!pixels) return LayerContentBounds{};
        LayerContentBounds bounds;
        if (!include_raster(bounds,*pixels,sampled.transform,0,0,remaining) || !include_style_halo(bounds,properties))
            return std::unexpected("Cannot determine video frame bounds or exceeds its work budget");
        return bounds;
    }
    const auto* asset = resolveAssetAt(document, layer, frame);
    if (!asset) {
        const auto* source = keyframedLayerSource(layer);
        if (source && (source->frameIndices.empty() || frame < source->frameIndices.front()))
            return LayerContentBounds{};
        return std::unexpected("The selected layer has no content at this frame");
    }
    auto bounds=measure_asset_content(document,*asset,sampled.transform,remaining);
    if (!bounds || !include_style_halo(*bounds,properties)) return std::unexpected("Cannot determine snap content bounds");
    return bounds;
}
} // namespace congregation::native

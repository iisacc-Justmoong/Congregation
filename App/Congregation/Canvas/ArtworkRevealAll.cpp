#include "Artwork.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <string>
#include <unordered_map>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Half-open asset-local bounds. Empty means all observed pixels have zero
// alpha. Instances own no image data and are valid beyond a scan invocation.
struct LocalBounds final {
    bool any = false;
    std::int64_t left = 0, top = 0, right = 0, bottom = 0;
};

// Scan borrowed raster data exactly once per asset, including transparent RGB
// without treating it as visible content. The explicit work counter bounds
// CPU and allocation pressure across all source assets in the transaction.
bool scan_pixels(const ::RasterLayer& raster, std::int64_t x, std::int64_t y,
                 std::uint64_t& work, LocalBounds& result
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                 ,const NativeRasterColor* native=nullptr,const DocumentColorEncoding* encoding=nullptr
#endif
                 )
{
    constexpr std::uint64_t limit = 64ULL * 1024 * 1024;
    if (raster.width <= 0 || raster.height <= 0) return false;
    const auto count = std::uint64_t(raster.width) * std::uint64_t(raster.height);
    if (count > limit || work > limit - count || raster.pixels.size() != count) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    unsigned bytes=0,channels=0;std::size_t stride=0;
    if (native) {
        if (!encoding) return false;
        bytes=encoding->depth==DocumentSampleDepth::U8 ? 1U : encoding->depth==DocumentSampleDepth::U16 ? 2U :
              encoding->depth==DocumentSampleDepth::F32 ? 4U : 0U;
        channels=documentColorChannels(*encoding);
        stride=std::size_t(channels+unsigned(native->alpha))*bytes;
        if (!stride || count>std::numeric_limits<std::size_t>::max()/stride || native->samples.size()!=count*stride) return false;
    }
#endif
    work += count;
    for (int row = 0; row < raster.height; ++row) {
        for (int column = 0; column < raster.width; ++column) {
            const auto index=std::size_t(row)*raster.width+column;
            bool occupied=(raster.pixels[index]>>24)!=0;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (native) {
                if (!native->alpha) occupied=true;
                else {
                    const auto* sample=native->samples.data()+index*stride+std::size_t(channels)*bytes;
                    std::uint32_t bits=0;for (unsigned byte=0;byte<bytes;++byte) bits|=std::uint32_t(sample[byte])<<(byte*8);
                    occupied=bytes==4 ? (bits&0x7fffffffU)!=0 : bits!=0;
                }
            }
#endif
            if (!occupied) continue;
            const auto px = x + column, py = y + row;
            if (!result.any) result = {true, px, py, px + 1, py + 1};
            else {
                result.left = std::min(result.left, px); result.top = std::min(result.top, py);
                result.right = std::max(result.right, px + 1); result.bottom = std::max(result.bottom, py + 1);
            }
        }
    }
    return true;
}

// Read dense or tiled bitmap content without retaining pointers after the
// caller returns. Unsupported representations fail instead of clipping data.
std::expected<LocalBounds, std::string> asset_bounds(const Asset& asset,const Document& document,int chunk_size,
                                                      std::uint64_t& work)
{
    LocalBounds result;
    if (const auto* bitmap = std::get_if<RasterAsset>(&asset)) {
        if (!scan_pixels(bitmap->pixels, 0, 0, work, result
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                         ,bitmap->nativeColor.get(),document.colorEncoding ? &*document.colorEncoding : nullptr
#endif
                         ))
            return std::unexpected("Reveal All exceeds the pixel-scan budget");
    } else if (const auto* chunks = std::get_if<ChunkedRasterAsset>(&asset)) {
        if (chunk_size <= 0 || chunk_size > 4096 || chunks->chunks.size() > 65536)
            return std::unexpected("Reveal All cannot scan the raster tiles");
        for (const auto& chunk : chunks->chunks) {
            if (chunk.pixels.width != chunk_size || chunk.pixels.height != chunk_size ||
                !scan_pixels(chunk.pixels, std::int64_t(chunk.column) * chunk_size,
                             std::int64_t(chunk.row) * chunk_size, work, result))
                return std::unexpected("Reveal All exceeds the raster-tile scan budget");
        }
    } else if (const auto* fill=std::get_if<FillLayerContent>(&asset)) {
        if (fill->extent.width<=0 || fill->extent.height<=0) return std::unexpected("Invalid fill extent");
        result={true,0,0,fill->extent.width,fill->extent.height};
    } else if (const auto* adjustment=std::get_if<AdjustmentLayerContent>(&asset)) {
        if (adjustment->extent.width<=0 || adjustment->extent.height<=0) return std::unexpected("Invalid adjustment extent");
        result={true,0,0,adjustment->extent.width,adjustment->extent.height};
    } else if (const auto* video=std::get_if<VideoAsset>(&asset)) {
        for (const auto& frame:video->frames)
            if (!scan_pixels(frame,0,0,work,result)) return std::unexpected("Reveal All exceeds the video scan budget");
    } else return std::unexpected("Reveal All cannot determine this asset's bounds");
    return result;
}

// The local vector hull includes Bezier controls, stroke radius and symbolic
// shape transforms. Its conservative rounding never clips editable paths.
std::expected<LocalBounds, std::string> vector_bounds(const VectorAsset& asset,std::uint64_t& work)
{
    constexpr std::uint64_t limit=64ULL*1024*1024;
    if (work>limit) return std::unexpected("Reveal All exceeds the vector work budget");
    auto remaining=limit-work;
    const auto bounds=vector_content_bounds(asset,remaining);work=limit-remaining;
    if (!bounds) return std::unexpected(bounds.error());
    if (!bounds->any) return LocalBounds{};
    constexpr auto low=double(std::numeric_limits<std::int32_t>::min());
    constexpr auto high=double(std::numeric_limits<std::int32_t>::max());
    if (bounds->left<low || bounds->top<low || bounds->right>high || bounds->bottom>high)
        return std::unexpected("Reveal All vector bounds exceed the coordinate range");
    return LocalBounds{true,std::int64_t(std::floor(bounds->left)),std::int64_t(std::floor(bounds->top)),
        std::int64_t(std::ceil(bounds->right)),std::int64_t(std::ceil(bounds->bottom))};
}

// Expand a document-space rectangle with a sampled asset-local rectangle. All
// four affine corners are required for reflections, rotation and shear. The
// integer result is conservative and rejects overflow before any conversion.
bool include_transformed(const LocalBounds& bounds, const AffineTransform& transform,
                         std::int64_t& left, std::int64_t& top,
                         std::int64_t& right, std::int64_t& bottom)
{
    if (!bounds.any) return true;
    const double determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!std::isfinite(determinant) || determinant == 0) return false;
    const std::array<Point, 4> corners{{{double(bounds.left), double(bounds.top)},
        {double(bounds.right), double(bounds.top)}, {double(bounds.right), double(bounds.bottom)},
        {double(bounds.left), double(bounds.bottom)}}};
    constexpr double low = double(std::numeric_limits<std::int32_t>::min());
    constexpr double high = double(std::numeric_limits<std::int32_t>::max());
    for (const auto point : corners) {
        const double x = transform.m11 * point.x + transform.m21 * point.y + transform.translationX;
        const double y = transform.m12 * point.x + transform.m22 * point.y + transform.translationY;
        if (!std::isfinite(x) || !std::isfinite(y) || x < low || y < low || x > high || y > high)
            return false;
        left = std::min(left, std::int64_t(std::floor(x))); top = std::min(top, std::int64_t(std::floor(y)));
        right = std::max(right, std::int64_t(std::ceil(x))); bottom = std::max(bottom, std::int64_t(std::ceil(y)));
    }
    return true;
}
} // namespace

// The owner thread grants this operation exclusive access to the document and
// selection. The detached plan and mask are prepared before publication; the
// existing history transaction validates locks and the final file commit.
bool Artwork::reveal_all()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before revealing all content");
    if (draft_.canvasMode != CanvasMode::Finite || !draft_.artboards.empty())
        return fail("Reveal All currently requires one finite canvas without artboards");
    constexpr std::uint64_t pixel_limit = 64ULL * 1024 * 1024;
    constexpr std::uint64_t sample_limit = 1024ULL * 1024;
    if (draft_.timeline.frameCount && draft_.layers.size() > sample_limit / draft_.timeline.frameCount)
        return fail("Reveal All exceeds the frame-scan budget");
    try {
        std::int64_t left = 0, top = 0, right = draft_.extent.width, bottom = draft_.extent.height;
        std::uint64_t work = 0;
        std::unordered_map<const Asset*, LocalBounds> cached;
        for (const auto& layer : draft_.layers) {
            if (layerRole(layer) != LayerRole::Artwork) continue;
            const auto& properties = layerProperties(layer);
            if (properties.artboardId) return fail("Reveal All cannot resolve artboard-clipped content");
            double haloX=0,haloY=0;
            for (const auto& effect:properties.appearance.styles.effects) if (effect.enabled) {
                haloX=std::max(haloX,3*effect.radius+std::abs(effect.offsetX)+2);
                haloY=std::max(haloY,3*effect.radius+std::abs(effect.offsetY)+2);
            }
            auto group=draft_.relations.groups.groupOf(properties.id);std::size_t depth=0;
            while (!group.empty()) {
                if (++depth>draft_.relations.groups.groups().size()) return fail("Invalid layer group");
                const auto* parent=draft_.relations.groups.find(group);
                if (!parent) return fail("The layer group is unavailable");
                double x=0,y=0;
                for (const auto& effect:parent->appearance.styles.effects) if (effect.enabled) {
                    x=std::max(x,3*effect.radius+std::abs(effect.offsetX)+2);
                    y=std::max(y,3*effect.radius+std::abs(effect.offsetY)+2);
                }
                haloX+=x;haloY+=y;group=parent->parentId;
            }
            if (!std::isfinite(haloX) || !std::isfinite(haloY) || haloX>pixel_limit || haloY>pixel_limit)
                return fail("Reveal All style bounds exceed the work budget");
            for (FrameIndex frame = 0; frame < draft_.timeline.frameCount; ++frame) {
                const auto* asset = resolveAssetAt(draft_, layer, frame);
                if (const auto* video=std::get_if<VideoLayer>(&layer))
                    if (const auto* edited=videoFrameOverrideAt(draft_,*video,frame)) asset=findAsset(draft_,edited->id);
                if (!asset) continue;
                auto found = cached.find(asset);
                if (found == cached.end()) {
                    const auto* vector = std::get_if<VectorAsset>(asset);
                    auto bounds = vector ? vector_bounds(*vector,work) : asset_bounds(*asset,draft_,draft_.infiniteCanvas.chunkSize,work);
                    if (!bounds) return fail(bounds.error());
                    found = cached.emplace(asset, *bounds).first;
                }
                if (!found->second.any) continue;
                auto x0=std::numeric_limits<std::int64_t>::max(),y0=x0;
                auto x1=std::numeric_limits<std::int64_t>::min(),y1=x1;
                if (!include_transformed(found->second, sampleLayerAt(draft_, layer, frame).transform,x0,y0,x1,y1))
                    return fail("Reveal All content bounds are invalid or out of range");
                const auto hx=std::int64_t(std::ceil(haloX)),hy=std::int64_t(std::ceil(haloY));
                left=std::min(left,x0-hx);top=std::min(top,y0-hy);
                right=std::max(right,x1+hx);bottom=std::max(bottom,y1+hy);
            }
        }
        const auto width = right - left, height = bottom - top;
        constexpr auto maximum = std::numeric_limits<std::int32_t>::max();
        if (width <= 0 || height <= 0 || width > maximum || height > maximum ||
            -left > maximum || -top > maximum || std::uint64_t(width) * std::uint64_t(height) > pixel_limit)
            return fail("Reveal All canvas bounds exceed the supported size");
        if (left == 0 && top == 0 && width == draft_.extent.width && height == draft_.extent.height) {
            error_.clear(); return true;
        }
        const CanvasRegion source = canvasRegion(draft_);
        const CanvasRegion target{{0, 0}, {int(width), int(height)}};
        const CanvasOrigin offset{int(-left), int(-top)};
        std::optional<SelectionTransition> transition;
        if (selection_) {
            const auto pixels = std::uint64_t(width) * std::uint64_t(height);
            if (pixels > history_budget_ || selection_->bytes() > history_budget_ - pixels)
                return fail("Reveal All exceeds the selection history budget");
            std::optional<RasterMask> materialized;
            const RasterMask* current = selection_->dense.get();
            if (selection_->tiled) {
                if (selection_->tiled->domain() != source) return fail("Selection no longer matches the canvas");
                auto mask = selection_->tiled->materialize(source);
                if (!mask) return fail(mask.error());
                materialized = std::move(*mask); current = &*materialized;
            }
            if (!current || current->extent != source.extent ||
                current->alpha.size() != std::uint64_t(source.extent.width) * source.extent.height)
                return fail("Selection no longer matches the canvas");
            auto expanded = std::make_shared<RasterMask>(RasterMask{target.extent,
                std::vector<std::uint8_t>(std::size_t(pixels), 0)});
            for (int row = 0; row < source.extent.height; ++row)
                std::copy_n(current->alpha.begin() + std::size_t(row) * source.extent.width,
                            source.extent.width, expanded->alpha.begin() +
                            std::size_t(row + offset.y) * target.extent.width + offset.x);
            auto next = std::make_shared<SelectionValue>(); next->dense = std::move(expanded);
            transition = SelectionTransition{selection_, std::move(next)};
        }
        CanvasGeometryPlan plan{draft_.authorship.revision(), draft_.canvasMode, source, target, offset};
        DocumentHistory transaction(draft_);
        const auto applied = transaction.applyCanvasGeometry(plan, "Reveal all content");
        if (!applied.ok()) { restore_draft(); bind(); return fail(std::string(applied.message())); }
        if (!applied.changed) { error_.clear(); return true; }
        return commit(selected_, std::move(transition), {DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to reveal all content");
    }
}
} // namespace congregation::native

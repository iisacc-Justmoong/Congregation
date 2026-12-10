#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <Tool/RasterEditOperations.h>
#include <Shared/Data.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Intersect validated canvas regions using widened arithmetic; the result is
// bounded by both inputs and does not retain either borrowed value.
std::optional<CanvasRegion> intersect_regions(CanvasRegion first, CanvasRegion second)
{
    const auto left = std::max<std::int64_t>(first.origin.x, second.origin.x);
    const auto top = std::max<std::int64_t>(first.origin.y, second.origin.y);
    const auto right = std::min(std::int64_t(first.origin.x) + first.extent.width,
                                std::int64_t(second.origin.x) + second.extent.width);
    const auto bottom = std::min(std::int64_t(first.origin.y) + first.extent.height,
                                 std::int64_t(second.origin.y) + second.extent.height);
    if (right <= left || bottom <= top) return {};
    return CanvasRegion{{int(left), int(top)}, {int(right - left), int(bottom - top)}};
}

// Map a bounded world rectangle to a conservative asset-local rectangle.
// Degenerate or unrepresentable transforms are rejected before allocation.
std::optional<CanvasRegion> local_bounds(CanvasRegion world, const AffineTransform& transform)
{
    const double determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!std::isfinite(determinant) || determinant == 0) return {};
    const double left = world.origin.x, top = world.origin.y;
    const double right = left + world.extent.width, bottom = top + world.extent.height;
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {left, bottom}, {right, bottom}}};
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const auto& point : corners) {
        const double x = point.x - transform.translationX, y = point.y - transform.translationY;
        const double local_x = (transform.m22 * x - transform.m21 * y) / determinant;
        const double local_y = (-transform.m12 * x + transform.m11 * y) / determinant;
        if (!std::isfinite(local_x) || !std::isfinite(local_y)) return {};
        x0 = std::min(x0, local_x); y0 = std::min(y0, local_y);
        x1 = std::max(x1, local_x); y1 = std::max(y1, local_y);
    }
    x0 = std::floor(x0); y0 = std::floor(y0); x1 = std::ceil(x1); y1 = std::ceil(y1);
    if (x0 < -1000000000. || y0 < -1000000000. || x1 > 1000000000. || y1 > 1000000000. ||
        x1 <= x0 || y1 <= y0) return {};
    return CanvasRegion{{int(x0), int(y0)}, {int(x1 - x0), int(y1 - y0)}};
}

// Project a changed asset rectangle into the document for clipboard rendering.
std::optional<CanvasRegion> world_bounds(CanvasRegion local, const AffineTransform& transform)
{
    const double left = local.origin.x, top = local.origin.y;
    const double right = left + local.extent.width, bottom = top + local.extent.height;
    const std::array<Point, 4> corners{{{left, top}, {right, top}, {left, bottom}, {right, bottom}}};
    double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
    for (const auto& point : corners) {
        const double x = transform.m11 * point.x + transform.m21 * point.y + transform.translationX;
        const double y = transform.m12 * point.x + transform.m22 * point.y + transform.translationY;
        if (!std::isfinite(x) || !std::isfinite(y)) return {};
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
    x0 = std::floor(x0); y0 = std::floor(y0); x1 = std::ceil(x1); y1 = std::ceil(y1);
    if (x0 < -1000000000. || y0 < -1000000000. || x1 > 1000000000. || y1 > 1000000000. ||
        x1 <= x0 || y1 <= y0) return {};
    return CanvasRegion{{int(x0), int(y0)}, {int(x1 - x0), int(y1 - y0)}};
}

std::optional<CanvasRegion> unite_regions(std::optional<CanvasRegion> current, CanvasRegion next)
{
    if (!current) return next;
    const auto left = std::min<std::int64_t>(current->origin.x, next.origin.x);
    const auto top = std::min<std::int64_t>(current->origin.y, next.origin.y);
    const auto right = std::max(std::int64_t(current->origin.x) + current->extent.width,
                                std::int64_t(next.origin.x) + next.extent.width);
    const auto bottom = std::max(std::int64_t(current->origin.y) + current->extent.height,
                                 std::int64_t(next.origin.y) + next.extent.height);
    if (right - left > std::numeric_limits<int>::max() || bottom - top > std::numeric_limits<int>::max())
        return {};
    return CanvasRegion{{int(left), int(top)}, {int(right - left), int(bottom - top)}};
}

// Resolve a mask's display transform without retaining the borrowed document.
// The same composition is used for mask painting and renderer sampling.
struct MaskTarget final {const RasterAsset* asset;LayerMask mask;AffineTransform transform;};
std::optional<MaskTarget> mask_target(const Document& document,const std::string& layerId,FrameIndex frame)
{
    const auto* item=findLayer(document,layerId);
    if (!item || !layerProperties(*item).appearance.rasterMask) return {};
    const auto& properties=layerProperties(*item);
    const auto& mask=*properties.appearance.rasterMask;
    const auto* asset=findRasterAsset(document,mask.assetId);
    if (!asset || asset->pixels.width<=0 || asset->pixels.height<=0 ||
        std::uint64_t(asset->pixels.width)*asset->pixels.height!=asset->pixels.pixels.size()) return {};
    const auto layerTransform=sampleLayerAt(document,*item,frame).transform;
    const auto concatenate=[](const AffineTransform& a,const AffineTransform& b) {
        return AffineTransform{a.m11*b.m11+a.m21*b.m12,a.m12*b.m11+a.m22*b.m12,
           a.m11*b.m21+a.m21*b.m22,a.m12*b.m21+a.m22*b.m22,
           a.m11*b.translationX+a.m21*b.translationY+a.translationX,
           a.m12*b.translationX+a.m22*b.translationY+a.translationY};
    };
    auto t=mask.linkedToLayer ? concatenate(layerTransform,mask.transform) : mask.transform;
    if (!mask.linkedToLayer && properties.artboardId) {
        const auto* board=findArtboard(document,*properties.artboardId);
        if (!board) return {};
        if (board->geometry) t=concatenate(board->geometry->transform,t);
        else {t.translationX+=board->region.origin.x;t.translationY+=board->region.origin.y;}
    }
    const auto determinant=t.m11*t.m22-t.m12*t.m21;
    if (!std::isfinite(determinant) || determinant==0 || !std::isfinite(t.translationX) || !std::isfinite(t.translationY)) return {};
    return MaskTarget{asset,mask,t};
}

// Return the stored channel itself, independent of display density or inversion.
// No source pixels are modified and invalid native coverage is never hidden.
std::optional<double> mask_sample(const MaskTarget& target,std::size_t index)
{
    if (index>=target.asset->pixels.pixels.size()) return {};
    const auto pixel=target.asset->pixels.pixels[index];
    if (target.mask.channel==MaskChannel::Alpha) return double(pixel>>24)/255.;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    if (target.asset->nativeMask) {
        const auto value=nativeMaskCoverageAt(*target.asset->nativeMask,index);
        return value;
    }
#endif
    return (0.2126*((pixel>>16)&255U)+0.7152*((pixel>>8)&255U)+0.0722*(pixel&255U))/255.;
}
}

// A plan owns its replacement and the identities needed to reject stale work.
// It never owns or invokes the originating Artwork or a system resource.
struct SelectionPixelEditData final {
    struct Patch final {
        CanvasRegion region;
        std::vector<std::uint32_t> pixels;
    };
    std::filesystem::path recovery;
    std::uint64_t revision = 0;
    std::string layer;
    FrameIndex frame = 0;
    std::shared_ptr<const RasterMask> dense_selection;
    std::shared_ptr<const TiledMask> tiled_selection;
    std::string asset;
    std::vector<Patch> patches;
    bool mask_target = false;
    bool video_target = false;
    std::shared_ptr<const RasterAsset> mask_replacement;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    std::shared_ptr<const RasterAsset> native_replacement;
    std::optional<CanvasRegion> native_region;
#endif
    bool chunked = false;
    bool changed = false;
};

std::optional<SelectionClipboardPixels> Artwork::copy_selected_mask_pixels(FrameIndex frame)
{
    const auto target=mask_target(draft_,selected_,frame);
    if (!target) {fail("The selected mask or its transform is unavailable");return {};}
    const auto canvas=active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent!=draft_.extent) ||
        (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent}) ||
        (!selection_->dense && !selection_->tiled))) {fail("Selection no longer matches the canvas");return {};}
    auto region=selection_ ? selection_bounds() : std::optional<CanvasRegion>{canvas};
    if (region) region=intersect_regions(*region,canvas);
    if (!region) {fail("The selection contains no mask pixels");return {};}
    const auto count=std::uint64_t(region->extent.width)*region->extent.height;
    if (count>64ULL*1024*1024 || count>history_budget_/16) {fail("The copied mask exceeds the working budget");return {};}
    try {
        auto pixels=makeRasterLayer(region->extent.width,region->extent.height,0);
        const auto& t=target->transform;const auto determinant=t.m11*t.m22-t.m12*t.m21;
        for (int y=0;y<pixels.height;++y) for (int x=0;x<pixels.width;++x) {
            const auto wx=double(region->origin.x)+x+.5,wy=double(region->origin.y)+y+.5;
            const auto dx=wx-t.translationX,dy=wy-t.translationY;
            const auto sx=(t.m22*dx-t.m21*dy)/determinant,sy=(-t.m12*dx+t.m11*dy)/determinant;
            double sample=target->mask.outsideCoverage;
            if (std::isfinite(sx) && std::isfinite(sy) && sx>=0 && sy>=0 &&
                sx<target->asset->pixels.width && sy<target->asset->pixels.height) {
                const auto value=mask_sample(*target,std::size_t(sy)*target->asset->pixels.width+std::size_t(sx));
                if (!value) {fail("The selected mask has invalid coverage");return {};}
                sample=*value;
            }
            if (!std::isfinite(sample) || sample<0 || sample>1) {fail("The selected mask has invalid coverage");return {};}
            const auto gray=std::uint32_t(std::lround(sample*255.));
            const auto alpha=std::uint32_t(selection_coverage(wx,wy));
            pixels.pixels[std::size_t(y)*pixels.width+x]=(alpha<<24)|gray*0x010101U;
        }
        error_.clear();return SelectionClipboardPixels{std::move(pixels),region->origin};
    } catch (const std::bad_alloc&) {fail("Insufficient memory to copy the selected mask");return {};}
}

std::optional<SelectionPixelEdit> Artwork::prepare_selected_mask_pixels(FrameIndex frame,bool includeClipboard,
                                                                       std::uint32_t background)
{
    const auto target=mask_target(draft_,selected_,frame);
    if (!target) {fail("The selected mask or its transform is unavailable");return {};}
    const auto* item=findLayer(draft_,selected_);
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (!item || hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Structure)) {
        fail("The selected layer is locked");return {};
    }
    const auto canvas=active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent!=draft_.extent) ||
        (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent}) ||
        (!selection_->dense && !selection_->tiled))) {fail("Selection no longer matches the canvas");return {};}
    auto world=selection_ ? selection_bounds() : std::optional<CanvasRegion>{canvas};
    if (world) world=intersect_regions(*world,canvas);
    const auto local=world ? local_bounds(*world,target->transform) : std::optional<CanvasRegion>{};
    if (world && !local) {fail("The mask selection exceeds the coordinate range");return {};}
    const auto part=local ? intersect_regions(*local,{{0,0},{target->asset->pixels.width,target->asset->pixels.height}})
                          : std::optional<CanvasRegion>{};
    const auto count=target->asset->pixels.pixels.size();
    if (count>64ULL*1024*1024 || count>history_budget_/16) {fail("The mask edit exceeds the working budget");return {};}
    try {
        auto data=std::make_shared<SelectionPixelEditData>();
        data->recovery=recovery_;data->revision=file_.revision();data->layer=selected_;data->frame=frame;
        data->dense_selection=selection_mask_handle();data->tiled_selection=tiled_selection_handle();
        data->asset=target->asset->id;data->mask_target=true;
        std::vector<std::uint8_t> amount(count,0);
        if (part) for (int y=part->origin.y;y<part->origin.y+part->extent.height;++y)
            for (int x=part->origin.x;x<part->origin.x+part->extent.width;++x) {
                const auto& t=target->transform;
                const auto wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX;
                const auto wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY;
                if (std::isfinite(wx) && std::isfinite(wy) && wx>=canvas.origin.x && wy>=canvas.origin.y &&
                    wx<double(canvas.origin.x)+canvas.extent.width && wy<double(canvas.origin.y)+canvas.extent.height)
                    amount[std::size_t(y)*target->asset->pixels.width+x]=selection_coverage(wx,wy);
            }
        const double gray=(0.2126*((background>>16)&255U)+0.7152*((background>>8)&255U)+0.0722*(background&255U))/255.;
        RasterAsset replacement;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API) && defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (target->asset->nativeMask && target->mask.channel==MaskChannel::Luminance) {
            auto native=prepare_native_mask_fill(*target->asset,target->asset->id,amount,gray,history_budget_-amount.size());
            if (!native) {fail(native.error());return {};}
            data->changed=native->nativeMask->samples!=target->asset->nativeMask->samples ||
                          native->pixels.pixels!=target->asset->pixels.pixels;
            replacement=std::move(*native);
        } else
#endif
        {
            replacement.id=target->asset->id;replacement.pixels=target->asset->pixels;
            for (std::size_t i=0;i<count;++i) if (amount[i]) {
                const auto before=mask_sample(*target,i);
                if (!before) {fail("The selected mask has invalid coverage");return {};}
                const auto value=*before+(gray-*before)*double(amount[i])/255.;
                const auto v=std::uint32_t(std::lround(std::clamp(value,0.,1.)*255.));
                auto& pixel=replacement.pixels.pixels[i];
                const auto after=target->mask.channel==MaskChannel::Alpha ? (pixel&0x00ffffffU)|(v<<24)
                                                                         : (pixel&0xff000000U)|v*0x010101U;
                data->changed|=after!=pixel;pixel=after;
            }
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            if (target->asset->nativeMask) {
                auto native=*target->asset->nativeMask;
                native.preview=replacement.pixels.pixels;
                replacement.nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(native));
            }
#endif
        }
        if (data->changed) data->mask_replacement=std::make_shared<const RasterAsset>(std::move(replacement));
        SelectionPixelEdit result;
        if (includeClipboard && world) {
            auto copied=copy_selected_mask_pixels(frame);
            if (!copied) return {};
            result.clipboard=std::move(copied->pixels);result.clipboard_origin=copied->origin;
        }
        result.prepared_=std::move(data);error_.clear();return result;
    } catch (const std::bad_alloc&) {fail("Insufficient memory for the selected mask edit");return {};}
}

std::optional<SelectionPixelEdit> Artwork::prepare_selected_pixels(FrameIndex frame, bool include_clipboard,
                                                                   std::optional<std::uint32_t> maskBackground)
{
    if (!file_.isOpen()) { fail("The working file is unavailable; reopen it to resolve the external change"); return {}; }
    if (stroke_active()) { fail("Finish the current stroke before editing selected pixels"); return {}; }
    if (selected_nodes_include_group()) { fail("Select an individual layer before editing pixels");return {}; }
    if (frame >= draft_.timeline.frameCount) { fail("The current frame is outside the document timeline"); return {}; }
    if (layer_mask_selected()) {
        if (!maskBackground) {fail("A background color is required to clear a layer mask");return {};}
        return prepare_selected_mask_pixels(frame,include_clipboard,*maskBackground);
    }
    const auto* selected = findLayer(draft_, selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                      !std::holds_alternative<DynamicBitmapLayer>(*selected)
#if CONGREGATION_LAYER_SLICE_API
                      && !std::holds_alternative<VideoLayer>(*selected)
#endif
                      )) {
        fail("Select an editable bitmap layer"); return {};
    }
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency) ||
        hasLayerLock(locks,LayerLock::Structure)) {
        fail("The selected layer is locked"); return {};
    }
    const auto sample = sampleLayerAt(draft_, *selected, frame);
    const auto& transform = sample.transform;
    const auto determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!sample.visible || !std::isfinite(determinant) || determinant == 0 ||
        !std::isfinite(transform.translationX) || !std::isfinite(transform.translationY)) {
        fail("The selected layer is hidden or has a degenerate transform"); return {};
    }
    const auto* asset = resolveAssetAt(draft_, *selected, frame);
#if CONGREGATION_LAYER_SLICE_API
    const auto* video=std::get_if<VideoLayer>(selected);
    const auto* bitmap=video ? videoFrameOverrideAt(draft_,*video,frame) : asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* pixels=video ? resolveVideoFrameAt(draft_,*video,frame) : bitmap ? &bitmap->pixels : nullptr;
    const auto* chunks=!video && asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
#else
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* chunks = asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
    const auto* pixels=bitmap ? &bitmap->pixels : nullptr;
#endif
    if ((!pixels && !chunks) || (bitmap && (bitmap->scene3D || bitmap->nativeMask))) {
        fail("The current frame has no supported raster bitmap"); return {};
    }
    const auto canvas = active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled))) {
        fail("Selection no longer matches the canvas"); return {};
    }
    try {
        auto data = std::make_shared<SelectionPixelEditData>();
        data->recovery = recovery_; data->revision = file_.revision(); data->layer = selected_; data->frame = frame;
        data->dense_selection = selection_mask_handle(); data->tiled_selection = tiled_selection_handle();
#if CONGREGATION_LAYER_SLICE_API
        data->video_target=video!=nullptr;
        if (video && !bitmap) {
            const auto* source=staticLayerSource(*selected);
            if (!source) {fail("The video source is unavailable");return {};}
            data->asset=source->assetId;
        } else
#endif
            data->asset = bitmap ? bitmap->id : chunks->id;
        const auto coverage = [&](int x, int y) {
            const double wx = transform.m11 * (x + .5) + transform.m21 * (y + .5) + transform.translationX;
            const double wy = transform.m12 * (x + .5) + transform.m22 * (y + .5) + transform.translationY;
            return std::isfinite(wx) && std::isfinite(wy) && wx >= canvas.origin.x && wy >= canvas.origin.y &&
                   wx < double(canvas.origin.x) + canvas.extent.width && wy < double(canvas.origin.y) + canvas.extent.height
                       ? selection_coverage(wx, wy) : std::uint8_t{0};
        };
        auto world = selection_ ? selection_bounds() : std::optional<CanvasRegion>{canvas};
        if (world) world = intersect_regions(*world, canvas);
        const auto local = world ? local_bounds(*world, transform) : std::optional<CanvasRegion>{};
        if (world && !local) { fail("Selection exceeds the asset coordinate range"); return {}; }
        std::uint64_t visited = 0, stored = 0;
        // The engine consumes owned tiles. Keeping each tile bounded avoids a
        // canvas-sized mask and lets the bitmap journal retain only changed tiles.
        const auto append = [&](CanvasRegion region, const auto& read) {
            constexpr int side = BitmapPreviewTileSide;
            const auto right = std::int64_t(region.origin.x) + region.extent.width;
            const auto bottom = std::int64_t(region.origin.y) + region.extent.height;
            for (auto top = std::int64_t(region.origin.y); top < bottom; top += side)
                for (auto left = std::int64_t(region.origin.x); left < right; left += side) {
                    const int width = int(std::min<std::int64_t>(side, right - left));
                    const int height = int(std::min<std::int64_t>(side, bottom - top));
                    const auto count = std::uint64_t(width) * height;
                    visited += count;
                    if (visited > 64ULL * 1024 * 1024) return fail("Selected pixel edit exceeds the working budget");
                    RasterImageData image{{{int(left), int(top)}, width, height},
                                          std::vector<std::uint32_t>(std::size_t(count))};
                    RasterSelectionData mask{image.bounds, std::vector<std::uint8_t>(std::size_t(count))};
                    bool candidate = false;
                    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                        const int ax = int(left) + x, ay = int(top) + y;
                        const auto i = std::size_t(y) * width + x;
                        image.argb[i] = read(ax, ay); mask.alpha[i] = coverage(ax, ay);
                        candidate |= (image.argb[i] >> 24) != 0 && mask.alpha[i] != 0;
                    }
                    if (!candidate) continue;
                    auto patch = SelectionClearPatch{}.execute(image, mask);
                    if (!patch) return fail("Cannot prepare the selected pixel edit");
                    if (patch->after.argb == image.argb) continue;
                    stored += count;
                    if (stored > history_budget_ / 16) return fail("Selected pixel edit exceeds the history budget");
                    data->patches.push_back({{{int(left), int(top)}, {width, height}}, std::move(patch->after.argb)});
                }
            return true;
        };
        if (pixels) {
            const auto& framePixels = *pixels;
            const auto count = std::uint64_t(framePixels.width) * std::uint64_t(framePixels.height);
            if (framePixels.width <= 0 || framePixels.height <= 0 || count != framePixels.pixels.size() ||
                count > 64ULL * 1024 * 1024) {
                fail("Selected pixel edit exceeds the working or history budget"); return {};
            }
            const auto part = local ? intersect_regions(*local, {{0, 0}, {framePixels.width, framePixels.height}})
                                    : std::optional<CanvasRegion>{};
            if (part && !append(*part, [&](int x, int y) { return framePixels.pixels[std::size_t(y) * framePixels.width + x]; }))
                return {};
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (part && bitmap && bitmap->nativeColor) {
                if (!draft_.colorEncoding || count>history_budget_/sizeof(double)) {
                    fail("The native selected pixel edit exceeds its working budget"); return {};
                }
                std::vector<double> retained(std::size_t(count),1.0);
                for (int y=part->origin.y;y<part->origin.y+part->extent.height;++y)
                    for (int x=part->origin.x;x<part->origin.x+part->extent.width;++x)
                        retained[std::size_t(y)*framePixels.width+x]=1.0-double(coverage(x,y))/255.0;
                const auto coverageBytes=retained.size()*sizeof(double);
                if (coverageBytes>=history_budget_) {fail("The native selected pixel edit exceeds its working budget");return {};}
                auto replacement=prepare_native_alpha_mask(*draft_.colorEncoding,*bitmap,bitmap->id,retained,
                                                          history_budget_-coverageBytes);
                if (!replacement || !replacement->nativeColor) {
                    fail(replacement ? "The native selected pixel edit returned no channels" : replacement.error());return {};
                }
                if (replacement->nativeColor->alpha!=bitmap->nativeColor->alpha ||
                    replacement->nativeColor->samples!=bitmap->nativeColor->samples) {
                    data->native_region=*part;
                    data->native_replacement=std::make_shared<const RasterAsset>(std::move(*replacement));
                }
            }
#endif
        } else {
            data->chunked = true;
            const int side = draft_.infiniteCanvas.chunkSize;
            if (side <= 0 || side > 4096) { fail("Invalid raster chunk size"); return {}; }
            if (local) for (const auto& chunk : chunks->chunks) {
                const auto left = std::int64_t(chunk.column) * side, top = std::int64_t(chunk.row) * side;
                if (left < -1000000000LL || top < -1000000000LL || left + side > 1000000000LL ||
                    top + side > 1000000000LL || chunk.pixels.width != side || chunk.pixels.height != side ||
                    chunk.pixels.pixels.size() != std::size_t(side) * side) {
                    fail("Invalid raster chunk coordinates or pixels"); return {};
                }
                const auto part = intersect_regions(*local, {{int(left), int(top)}, {side, side}});
                if (!part) continue;
                if (!append(*part, [&](int x, int y) {
                    return chunk.pixels.pixels[std::size_t(y - top) * side + std::size_t(x - left)];
                })) return {};
            }
        }
        data->changed = !data->patches.empty();
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (bitmap && bitmap->nativeColor) data->changed=bool(data->native_replacement);
#endif
        SelectionPixelEdit result;
        if (include_clipboard && data->changed) {
            std::optional<CanvasRegion> region;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (data->native_region) {
                region=world_bounds(*data->native_region,transform);
                if (!region) {fail("Selected pixels exceed the clipboard coordinate range");return {};}
            }
#endif
            for (const auto& patch : data->patches) {
                const auto bounds = world_bounds(patch.region, transform);
                if (!bounds) { fail("Selected pixels exceed the clipboard coordinate range"); return {}; }
                region = unite_regions(region, *bounds);
                if (!region) { fail("Selected clipboard bounds are too large"); return {}; }
            }
            if (region && world) region = intersect_regions(*region, *world);
            if (!region) { fail("Selected pixels are outside the active canvas"); return {}; }
            const auto area = std::uint64_t(region->extent.width) * region->extent.height;
            if (area > 64ULL * 1024 * 1024 || area > history_budget_ / 16) {
                fail("Selected clipboard image exceeds the working budget"); return {};
            }
            const auto found = std::find_if(draft_.layers.begin(), draft_.layers.end(),
                [&](const auto& item) { return layerProperties(item).id == selected_; });
            const auto index = std::size_t(std::distance(draft_.layers.begin(), found));
            auto rendered = renderFrameLayerTiles(draft_, frame, index, {{*region, region->extent}});
            if (!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size() != 1) {
                fail(rendered.message.empty() ? "Cannot render the selected layer" : rendered.message); return {};
            }
            auto& frame_pixels = rendered.tiles.front().pixels;
            RasterImageData clipboard_image{{{region->origin.x, region->origin.y}, region->extent.width, region->extent.height},
                                             std::move(frame_pixels.pixels)};
            RasterSelectionData clipboard_mask{clipboard_image.bounds, std::vector<std::uint8_t>(std::size_t(area), 0)};
            for (int y = 0; y < region->extent.height; ++y) for (int x = 0; x < region->extent.width; ++x)
                clipboard_mask.alpha[std::size_t(y) * region->extent.width + x] =
                    selection_coverage(double(region->origin.x) + x + .5, double(region->origin.y) + y + .5);
            auto cut = SelectionCutPatch{}.execute(clipboard_image, clipboard_mask);
            if (!cut) { fail("Cannot prepare the selected clipboard pixels"); return {}; }
            result.clipboard = makeRasterLayer(region->extent.width, region->extent.height, 0);
            result.clipboard.pixels = std::move(cut->clipboard.argb);
            result.clipboard_origin = region->origin;
        }
        result.prepared_ = std::move(data);
        error_.clear();
        return result;
    } catch (const std::bad_alloc&) { fail("Insufficient memory for selected pixels"); return {}; }
}

bool Artwork::commit_selected_pixels(SelectionPixelEdit plan)
{
    const auto& data = plan.prepared_;
    if (!data || !file_.isOpen() || stroke_active() || data->recovery != recovery_ ||
        data->revision != file_.revision() || data->layer != selected_ || data->mask_target!=layer_mask_selected() ||
        data->dense_selection != selection_mask_handle() || data->tiled_selection != tiled_selection_handle())
        return fail("The selected pixel edit is no longer current");
    if (!data->changed) { error_.clear(); return true; }
    bool draft_edit_started = false;
    try {
        if (data->mask_target) {
            const auto target=mask_target(draft_,selected_,data->frame);
            if (!target || target->asset->id!=data->asset || !data->mask_replacement)
                return fail("The selected mask edit is no longer current");
            auto replacement=data->mask_replacement->pixels;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            auto native=data->mask_replacement->nativeMask;
#endif
            auto appearance=layerProperties(*findLayer(draft_,selected_)).appearance;
            const auto prior=target->asset->id,newId=uuid(),key=selected_;
            appearance.rasterMask->assetId=newId;
            return edit([&](DocumentEditor& editor) {
                if (!editor.insertRasterAsset(newId,std::move(replacement)).ok()) return false;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (native) {
                    auto* inserted=findRasterAsset(draft_,newId);
                    if (!inserted) return false;
                    inserted->nativeMask=std::move(native);
                }
#endif
                if (!editor.setLayerAppearance(key,std::move(appearance)).ok()) return false;
                return !findAsset(draft_,prior) || !assetReferences(draft_,prior).empty() || editor.removeAsset(prior).ok();
            },{DocumentChangeKind::pixels,key,newId,data->frame});
        }
        if (data->chunked) {
            const auto* selected = findLayer(draft_, selected_);
            const auto* asset = selected ? resolveAssetAt(draft_, *selected, data->frame) : nullptr;
            const auto* original = asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr;
            if (!original || original->id != data->asset) return fail("The selected chunk asset is no longer current");
            const auto range = layerProperties(*selected).frameRange;
            const bool isolated = draft_.timeline.frameCount == 1 ||
                (range && range->firstFrame == data->frame && range->lastFrame == data->frame);
            const bool copy_frame = std::holds_alternative<DynamicBitmapLayer>(*selected) || !isolated ||
                                    assetReferences(draft_, original->id).size() > 1;
            const auto rollback = [&](std::string reason) { restore_draft(); bind(); return fail(std::move(reason)); };
            std::optional<ChunkFrameHistory> frame_history;
            std::string target = original->id;
            draft_edit_started = true;
            raster_.unbind(); chunks_.unbind();
            if (copy_frame) {
                auto content = *original;
                auto before = capture_frame_source(draft_, selected_);
                if (!before) return rollback("The current frame source is unavailable");
                DocumentEditor editor(draft_);
                if (!replace_frame_chunked(editor, data->frame, std::move(content), target)) return rollback(error_);
                auto after = capture_frame_source(draft_, selected_);
                if (!after) return rollback("The copied frame source is unavailable");
                frame_history = ChunkFrameHistory{selected_, data->asset, target, std::move(*before), std::move(*after)};
            }
            if (!chunks_.bind(draft_, target)) return rollback("Cannot bind the selected chunk target");
            std::vector<BitmapPatch> patches; patches.reserve(data->patches.size());
            for (const auto& patch : data->patches)
                patches.push_back({{{patch.region.origin.x, patch.region.origin.y}, patch.region.extent.width,
                                    patch.region.extent.height}, patch.pixels});
            if (!chunks_.replaceAssetPatches(patches)) return rollback(chunks_.lastError());
            return commit_compact_chunk_history(std::make_shared<ChunkedBitmapEditor>(chunks_), selected_,
                                                std::nullopt, std::nullopt, std::move(frame_history), data->frame);
        }
#if CONGREGATION_LAYER_SLICE_API
        if (data->video_target) {
            const auto* video=findVideoLayer(draft_,selected_);
            const auto* edited=video ? videoFrameOverrideAt(draft_,*video,data->frame) : nullptr;
            const auto* source=video ? std::get_if<StaticSource>(&video->source) : nullptr;
            const auto* original=video ? resolveVideoFrameAt(draft_,*video,data->frame) : nullptr;
            if (!original || (edited ? edited->id : source ? source->assetId : std::string{})!=data->asset)
                return fail("The selected video frame is no longer current");
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (data->native_replacement) {
                if (!edited || !edited->nativeColor || !data->native_replacement->nativeColor)
                    return fail("The native selected video frame is no longer current");
                auto output=data->native_replacement->pixels;
                auto color=data->native_replacement->nativeColor;
                return edit([&](DocumentEditor& editor) {
                    std::string replacement;
                    return replace_video_frame_bitmap(editor,data->frame,std::move(output),replacement,std::move(color));
                },{DocumentChangeKind::pixels,selected_,{},data->frame});
            }
#endif
            auto output=*original;
            for (const auto& patch:data->patches) for (int y=0;y<patch.region.extent.height;++y)
                std::copy_n(patch.pixels.begin()+std::size_t(y)*patch.region.extent.width,patch.region.extent.width,
                    output.pixels.begin()+std::size_t(patch.region.origin.y+y)*output.width+patch.region.origin.x);
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
                return replace_video_frame_bitmap(editor,data->frame,std::move(output),replacement);
            },{DocumentChangeKind::pixels,selected_,{},data->frame});
        }
#endif
        const auto* selected = findLayer(draft_, selected_);
        const auto* asset = selected ? resolveAssetAt(draft_, *selected, data->frame) : nullptr;
        const auto* original = asset ? std::get_if<RasterAsset>(asset) : nullptr;
        if (!original || original->id != data->asset) return fail("The selected bitmap is no longer current");
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (data->native_replacement) {
            if (!original->nativeColor || !data->native_replacement->nativeColor)
                return fail("The native selected pixel edit is no longer current");
            auto pixels=data->native_replacement->pixels;
            auto color=data->native_replacement->nativeColor;
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
                return replace_frame_bitmap(editor,data->frame,std::move(pixels),replacement,std::move(color));
            },{DocumentChangeKind::pixels,selected_,{},data->frame});
        }
#endif
        const auto range = layerProperties(*selected).frameRange;
        const bool isolated = draft_.timeline.frameCount == 1 ||
            (range && range->firstFrame == data->frame && range->lastFrame == data->frame);
        const bool copy_frame = std::holds_alternative<DynamicBitmapLayer>(*selected) || !isolated ||
                                assetReferences(draft_, original->id).size() > 1;
        if (!copy_frame) {
            std::vector<BitmapPatch> patches; patches.reserve(data->patches.size());
            std::optional<CanvasRegion> dirty;
            for (const auto& patch : data->patches) {
                patches.push_back({{{patch.region.origin.x, patch.region.origin.y}, patch.region.extent.width,
                                    patch.region.extent.height}, patch.pixels});
                dirty = unite_regions(dirty, patch.region);
                if (!dirty) return fail("Selected pixel bounds are too large");
            }
            auto journal = std::make_shared<BitmapEditor>(draft_, data->asset);
            if (!journal->isBound()) return fail("Cannot bind the selected bitmap");
            draft_edit_started = true;
            if (!journal->replacePatches(patches)) {
                auto reason = journal->lastError(); restore_draft(); bind(); return fail(std::move(reason));
            }
            return commit_raster_pixel_history(std::move(journal), selected_, data->frame, dirty);
        }
        auto pixels = original->pixels;
        for (const auto& patch : data->patches)
            for (int y = 0; y < patch.region.extent.height; ++y)
                std::copy_n(patch.pixels.begin() + std::size_t(y) * patch.region.extent.width,
                            patch.region.extent.width,
                            pixels.pixels.begin() + std::size_t(patch.region.origin.y + y) * pixels.width +
                                patch.region.origin.x);
        return edit([&](DocumentEditor& editor) {
            std::string replacement;
            return replace_frame_bitmap(editor, data->frame, std::move(pixels), replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, data->frame});
    } catch (const std::bad_alloc&) {
        if (draft_edit_started) {
            restore_draft();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        }
        return fail("Insufficient memory for selected pixel history");
    }
}
} // namespace congregation::native

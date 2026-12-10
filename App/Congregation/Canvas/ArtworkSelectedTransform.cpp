#include "Artwork.h"
#include "LayerContentGeometry.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <Render/Compositor.h>
#include <Tool/RasterEditOperations.h>
#include <Transform/RasterTransformOperations.h>
#include <Shared/Data.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <new>
#include <set>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Affine operations are detached values; the document and its assets remain
// borrowed only while the owner thread prepares a single replacement.
AffineTransform compose(const AffineTransform& a,const AffineTransform& b)
{
    return {a.m11*b.m11+a.m21*b.m12,a.m12*b.m11+a.m22*b.m12,
        a.m11*b.m21+a.m21*b.m22,a.m12*b.m21+a.m22*b.m22,
        a.m11*b.translationX+a.m21*b.translationY+a.translationX,
        a.m12*b.translationX+a.m22*b.translationY+a.translationY};
}
std::optional<AffineTransform> inverse(const AffineTransform& t)
{
    const auto det=t.m11*t.m22-t.m12*t.m21;
    if (!std::isfinite(det) || det==0) return {};
    AffineTransform out{t.m22/det,-t.m12/det,-t.m21/det,t.m11/det,0,0};
    out.translationX=-(out.m11*t.translationX+out.m21*t.translationY);
    out.translationY=-(out.m12*t.translationX+out.m22*t.translationY);
    return valid_layer_affine(out) ? std::optional{out} : std::nullopt;
}
RasterTransformMapping mapping(const AffineTransform& t)
{
    RasterTransformMapping result;
    result.matrix={t.m11,t.m21,t.translationX,t.m12,t.m22,t.translationY,0,0,1};
    return result;
}
bool charge(std::size_t& total,std::uint64_t count,std::size_t per,std::size_t maximum)
{
    if (total>maximum || (per && count>(maximum-total)/per)) return false;
    total+=std::size_t(count)*per;return true;
}
bool integer(double value) {return std::isfinite(value) && std::abs(value-std::round(value))<1e-9;}
}

// The document and selection are observed on the owner thread. A detached
// raster and selection are prepared before the single reversible commit;
// resource exhaustion or an invalid transform publishes no partial values.
bool Artwork::transform_fixed_selected_pixels(FixedLayerTransform operation,FrameIndex frame,
                                              std::optional<std::uint32_t> maskBackground)
{
    if (layer_mask_selected()) {
        if (!maskBackground) return fail("A background color is required to transform selected mask pixels");
        return transform_fixed_selected_mask(operation,frame,*maskBackground);
    }
    if (selected_layers().size()!=1) return fail("Select one bitmap layer to transform selected pixels");
    if (draft_.canvasMode!=CanvasMode::Finite || frame>=draft_.timeline.frameCount)
        return fail("Selected pixel transformation requires a finite canvas and valid frame");
    const auto* layer=findLayer(draft_,selected_);
    if (!layer || (!std::holds_alternative<StaticBitmapLayer>(*layer) &&
                   !std::holds_alternative<DynamicBitmapLayer>(*layer)
#if CONGREGATION_LAYER_SLICE_API
                   && !std::holds_alternative<VideoLayer>(*layer)
#endif
                   ))
        return fail("Select an editable bitmap layer");
    const auto properties=layerProperties(*layer);
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected layer is locked");
    const auto* asset=resolveAssetAt(draft_,*layer,frame);
#if CONGREGATION_LAYER_SLICE_API
    const auto* video=std::get_if<VideoLayer>(layer);
    const bool videoTarget=video!=nullptr;
    const auto* raster=video ? videoFrameOverrideAt(draft_,*video,frame) : asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* pixels=video ? resolveVideoFrameAt(draft_,*video,frame) : raster ? &raster->pixels : nullptr;
#else
    const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* pixels=raster ? &raster->pixels : nullptr;
#endif
    if (!pixels || (raster && (raster->scene3D || raster->nativeMask)) || pixels->width<=0 || pixels->height<=0)
        return fail("The selected frame has no editable raster");
    const auto bounds=selection_bounds();
    if (!bounds) return fail("The selection contains no pixels");
    const auto canvas=canvasRegion(draft_);
    const auto sample=sampleLayerAt(draft_,*layer,frame);
    const auto layerInverse=inverse(sample.transform);
    if (!sample.visible || !layerInverse) return fail("The selected layer has an invalid transform");
    try {
        AffineTransform world;
        switch (operation) {
        case FixedLayerTransform::rotate_180:world.m11=-1;world.m22=-1;break;
        case FixedLayerTransform::rotate_clockwise:world.m11=0;world.m21=-1;world.m12=1;world.m22=0;break;
        case FixedLayerTransform::rotate_counterclockwise:world.m11=0;world.m21=1;world.m12=-1;world.m22=0;break;
        case FixedLayerTransform::flip_horizontal:world.m11=-1;break;
        case FixedLayerTransform::flip_vertical:world.m22=-1;break;
        default:return fail("Unknown selected pixel transform");
        }
        const auto cx=double(bounds->origin.x)+bounds->extent.width*.5;
        const auto cy=double(bounds->origin.y)+bounds->extent.height*.5;
        world.translationX=cx-world.m11*cx-world.m21*cy;
        world.translationY=cy-world.m12*cx-world.m22*cy;
        const auto local=compose(compose(*layerInverse,world),sample.transform);
        LayerContentBounds selectedLocal;
        if (!include_world_rectangle(selectedLocal,*layerInverse,bounds->origin.x,bounds->origin.y,
            double(bounds->origin.x)+bounds->extent.width,double(bounds->origin.y)+bounds->extent.height))
            return fail("The selection is outside the supported coordinates");
        selectedLocal.left=std::max(0.,selectedLocal.left);selectedLocal.top=std::max(0.,selectedLocal.top);
        selectedLocal.right=std::min(double(pixels->width),selectedLocal.right);
        selectedLocal.bottom=std::min(double(pixels->height),selectedLocal.bottom);
        if (selectedLocal.right<=selectedLocal.left || selectedLocal.bottom<=selectedLocal.top)
            return fail("The selection does not intersect the layer");
        LayerContentBounds moved;
        if (!include_world_rectangle(moved,local,selectedLocal.left,selectedLocal.top,selectedLocal.right,selectedLocal.bottom))
            return fail("The transformed selection exceeds the supported coordinates");
        const auto left=std::floor(std::min(0.,moved.left)),top=std::floor(std::min(0.,moved.top));
        const auto right=std::ceil(std::max(double(pixels->width),moved.right));
        const auto bottom=std::ceil(std::max(double(pixels->height),moved.bottom));
        constexpr auto low=double(std::numeric_limits<std::int32_t>::min());
        constexpr auto high=double(std::numeric_limits<std::int32_t>::max());
        if (left<low || top<low || right>high || bottom>high || right-left>high || bottom-top>high ||
            right<=left || bottom<=top) return fail("The transformed raster exceeds the supported coordinates");
        const bool shifted=left!=0 || top!=0;
        if (shifted && hasLayerLock(locks,LayerLock::Transform)) return fail("The layer transform is locked");
        const DevicePixelRect output{{int(left),int(top)},int(right-left),int(bottom-top)};
        const auto sourceCount=std::uint64_t(pixels->width)*pixels->height;
        const auto outputCount=std::uint64_t(output.width)*output.height;
        const auto canvasCount=std::uint64_t(canvas.extent.width)*canvas.extent.height;
        std::size_t required=0;
        if (sourceCount!=pixels->pixels.size() || !charge(required,sourceCount,24,history_budget_) ||
            !charge(required,outputCount,8,history_budget_) || !charge(required,canvasCount,2,history_budget_) ||
            selection_->bytes()>history_budget_-required)
            return fail("Selected pixel transformation exceeds the working budget");
        std::optional<RasterMask> materialized;
        const RasterMask* selected=selection_->dense.get();
        if (selection_->tiled) {
            if (selection_->tiled->domain()!=canvas) return fail("Selection no longer matches the canvas");
            auto result=selection_->tiled->materialize(canvas);
            if (!result) return fail(result.error());
            materialized=std::move(*result);selected=&*materialized;
        }
        if (!selected || selected->extent!=canvas.extent || selected->alpha.size()!=canvasCount)
            return fail("Selection no longer matches the canvas");
        const DevicePixelRect sourceRect{{0,0},pixels->width,pixels->height};
        RasterSelectionData mask{sourceRect,std::vector<std::uint8_t>(std::size_t(sourceCount))};
        for (int y=0;y<sourceRect.height;++y) for (int x=0;x<sourceRect.width;++x) {
            const auto& t=sample.transform;
            const auto wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX;
            const auto wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY;
            mask.alpha[std::size_t(y)*sourceRect.width+x]=selection_coverage(wx,wy);
        }
        const bool aligned=integer(local.m11)&&integer(local.m12)&&integer(local.m21)&&integer(local.m22)&&
            integer(local.translationX)&&integer(local.translationY) &&
            std::abs(std::abs(local.m11)+std::abs(local.m21)-1)<1e-9 &&
            std::abs(std::abs(local.m12)+std::abs(local.m22)-1)<1e-9;
        const auto sampling=aligned ? TransformInterpolation::Nearest : TransformInterpolation::Bilinear;
        RasterLayer result;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        std::shared_ptr<const NativeRasterColor> nativeColor;
        if (raster && raster->nativeColor) {
            if (!draft_.colorEncoding) return fail("The native raster has no working color encoding");
            const auto localInverse=inverse(local);
            if (!localInverse) return fail("The native transform is invalid");
            const auto external=std::size_t(sourceCount)+std::size_t(canvasCount)*2+selection_->bytes();
            if (external>=history_budget_) return fail("The native transform exceeds its working budget");
            const CanvasRegion region{{output.origin.x,output.origin.y},{output.width,output.height}};
            auto prepared=prepare_native_transformed_selection(*draft_.colorEncoding,*raster,raster->id,mask.alpha,
                region,*localInverse,!aligned,history_budget_-external);
            if (!prepared) return fail(prepared.error());
            result=std::move(prepared->pixels);nativeColor=std::move(prepared->nativeColor);
        } else
#endif
        {
            RasterImageData image{sourceRect,pixels->pixels};
            auto cut=SelectionCutPatch{}.execute(image,mask);
            if (!cut) return fail("Cannot separate selected pixels");
            if (std::none_of(cut->clipboard.argb.begin(),cut->clipboard.argb.end(),[](auto p){return (p>>24)!=0;}))
                return fail("The selection contains no visible layer pixels");
            auto transformed=RasterTransformPreview{}.execute(cut->clipboard,mapping(local),output,sampling);
            if (!transformed) return fail("Cannot resample selected pixels");
            result=makeRasterLayer(output.width,output.height,0);
            for (int y=0;y<sourceRect.height;++y) for (int x=0;x<sourceRect.width;++x) {
                const auto dst=std::size_t(y-output.origin.y)*output.width+std::size_t(x-output.origin.x);
                result.pixels[dst]=cut->patch.after.argb[std::size_t(y)*sourceRect.width+x];
            }
            for (std::size_t i=0;i<result.pixels.size();++i)
                if (transformed->argb[i]>>24)
                    result.pixels[i]=compositeRasterPixel(transformed->argb[i],result.pixels[i],RasterBlendMode::SourceOver);
        }
        RasterSelectionData sourceSelection{{{canvas.origin.x,canvas.origin.y},canvas.extent.width,canvas.extent.height},selected->alpha};
        auto transformedSelection=SelectionTransformSession{}.execute(sourceSelection,mapping(world),sourceSelection.bounds,sampling);
        if (!transformedSelection) return fail("Cannot transform the selection boundary");
        auto next=std::make_shared<SelectionValue>();
        next->dense=std::make_shared<RasterMask>(RasterMask{canvas.extent,std::move(transformedSelection->alpha)});
        bool changed=shifted || result.width!=pixels->width || result.height!=pixels->height ||
                     result.pixels!=pixels->pixels;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (raster && raster->nativeColor) changed=changed || !nativeColor ||
            nativeColor->alpha!=raster->nativeColor->alpha || nativeColor->samples!=raster->nativeColor->samples;
#endif
        if (!changed) return change_selection_value(std::move(next));
        SelectionTransition transition{selection_,std::move(next)};
        // A negative output origin changes the coordinate system of the
        // whole layer. Detach and pad every referenced frame and original
        // before changing that origin, including held frames and footage that
        // is not currently exposed. Shared assets owned by other layers stay
        // untouched. Pixel buffers and native channel values are copied once
        // per unique asset, and the owner publishes them in the same undo.
        std::map<std::string,RasterAsset> rebased;
#if CONGREGATION_LAYER_SLICE_API
        std::optional<VideoAsset> rebasedVideo;
        std::string oldVideoId,newVideoId;
        const bool rebaseVideo=videoTarget && (shifted || output.width!=pixels->width || output.height!=pixels->height);
#else
        const bool rebaseVideo=false;
#endif
        if (shifted || rebaseVideo) {
            std::set<std::string> ids;
#if CONGREGATION_LAYER_SLICE_API
            if (video) {
                for (const auto& entry:video->playback.editedFrames) ids.insert(entry.assetId);
                const auto* value=staticLayerSource(*layer);
                const auto* original=value ? findVideoAsset(draft_,value->assetId) : nullptr;
                if (!original || original->frames.empty()) return fail("The original video frames are unavailable");
                oldVideoId=value->assetId;newVideoId=uuid();
                rebasedVideo.emplace();rebasedVideo->id=newVideoId;rebasedVideo->frameRate=original->frameRate;
                rebasedVideo->frames.reserve(original->frames.size());
                const auto dx=std::uint64_t(-left),dy=std::uint64_t(-top);
                for (const auto& old:original->frames) {
                    const auto count=std::uint64_t(output.width)*output.height;
                    if (old.width!=pixels->width || old.height!=pixels->height ||
                        std::uint64_t(old.width)*old.height!=old.pixels.size() ||
                        !charge(required,count,4,history_budget_))
                        return fail("Rebasing video exceeds the working budget");
                    auto padded=makeRasterLayer(output.width,output.height,0);
                    for (int y=0;y<old.height;++y)
                        std::copy_n(old.pixels.data()+std::size_t(y)*old.width,old.width,
                            padded.pixels.data()+(std::size_t(y)+std::size_t(dy))*output.width+std::size_t(dx));
                    rebasedVideo->frames.push_back(std::move(padded));
                }
            } else
#endif
            if (const auto* value=staticLayerSource(*layer)) ids.insert(value->assetId);
            for (const auto& owner:draft_.frames) for (const auto& key:owner.keyframes)
                if (key.layerId==selected_) ids.insert(key.assetId);
            if (const auto* dynamic=std::get_if<DynamicBitmapLayer>(layer)) {
                for (const auto& original:dynamic->originalFrames) ids.insert(original.assetId);
                if (dynamic->sourceFootage) for (const auto& id:dynamic->sourceFootage->frames) ids.insert(id);
            }
            if (!charge(required,selection_->bytes(),1,history_budget_))
                return fail("Rebasing animation exceeds the working budget");
            const auto dx=std::uint64_t(-left),dy=std::uint64_t(-top);
            for (const auto& id:ids) {
                const auto* source=findRasterAsset(draft_,id);
                if (!source || source->scene3D || source->nativeMask ||
                    source->pixels.width<=0 || source->pixels.height<=0)
                    return fail("An animation frame cannot be rebased as an ordinary raster");
                const auto w=rebaseVideo ? std::uint64_t(output.width) : std::uint64_t(source->pixels.width)+dx;
                const auto h=rebaseVideo ? std::uint64_t(output.height) : std::uint64_t(source->pixels.height)+dy;
                if (w>std::uint64_t(std::numeric_limits<int>::max()) || h>std::uint64_t(std::numeric_limits<int>::max()) ||
                    w*h>std::numeric_limits<std::size_t>::max() ||
                    std::uint64_t(source->pixels.width)*source->pixels.height!=source->pixels.pixels.size() ||
                    !charge(required,w*h,source->nativeColor ? 8 : 4,history_budget_))
                    return fail("Rebasing animation exceeds the working budget");
                RasterAsset padded;padded.id=uuid();padded.pixels=makeRasterLayer(int(w),int(h),0);
                for (int y=0;y<source->pixels.height;++y) {
                    const auto* begin=source->pixels.pixels.data()+std::size_t(y)*source->pixels.width;
                    auto* dest=padded.pixels.pixels.data()+(std::size_t(y)+std::size_t(dy))*std::size_t(w)+std::size_t(dx);
                    std::copy_n(begin,source->pixels.width,dest);
                }
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (source->nativeColor) {
                    if (!draft_.colorEncoding || source->nativeColor->preview!=source->pixels.pixels)
                        return fail("An animation frame has invalid native channels");
                    const auto& encoding=*draft_.colorEncoding;
                    const unsigned channels=documentColorChannels(encoding);
                    const unsigned bytes=encoding.depth==DocumentSampleDepth::U8 ? 1U :
                        encoding.depth==DocumentSampleDepth::U16 ? 2U : 4U;
                    const auto oldStride=std::size_t(channels+unsigned(source->nativeColor->alpha))*bytes;
                    const auto stride=std::size_t(channels+1)*bytes;
                    const auto oldCount=source->pixels.pixels.size();
                    if (oldCount>std::numeric_limits<std::size_t>::max()/oldStride ||
                        source->nativeColor->samples.size()!=oldCount*oldStride ||
                        !charge(required,w*h,stride,history_budget_))
                        return fail("Rebasing native animation exceeds the working budget");
                    NativeRasterColor native;native.alpha=true;native.samples.assign(std::size_t(w*h)*stride,0);
                    for (int y=0;y<source->pixels.height;++y) for (int x=0;x<source->pixels.width;++x) {
                        const auto oldIndex=std::size_t(y)*source->pixels.width+x;
                        const auto newIndex=(std::size_t(y)+std::size_t(dy))*std::size_t(w)+std::size_t(x)+std::size_t(dx);
                        const auto* old=source->nativeColor->samples.data()+oldIndex*oldStride;
                        auto* dest=native.samples.data()+newIndex*stride;
                        std::copy_n(old,std::size_t(channels)*bytes,dest);
                        if (source->nativeColor->alpha) std::copy_n(old+std::size_t(channels)*bytes,bytes,dest+std::size_t(channels)*bytes);
                        else {
                            const auto opaque=bytes==1 ? 0xffU : bytes==2 ? 0xffffU : std::bit_cast<std::uint32_t>(1.0f);
                            for (unsigned byte=0;byte<bytes;++byte) dest[std::size_t(channels)*bytes+byte]=std::uint8_t(opaque>>(byte*8));
                        }
                    }
                    native.preview=padded.pixels.pixels;
                    padded.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
                }
#endif
                rebased.emplace(id,std::move(padded));
            }
        }
        auto transform=properties.transform;
        transform.translationX+=transform.m11*left+transform.m21*top;
        transform.translationY+=transform.m12*left+transform.m22*top;
        auto appearance=properties.appearance;
        const auto shift=[&](std::optional<iiSharedCanvas::LayerMask>& value) {
            if (value && value->linkedToLayer) {value->transform.translationX-=left;value->transform.translationY-=top;}
        };
        shift(appearance.rasterMask);shift(appearance.vectorMask);shift(appearance.filterMask);
        for (auto& entry:appearance.maskStack) if (entry.mask.linkedToLayer) {
            entry.mask.transform.translationX-=left;entry.mask.transform.translationY-=top;
        }
        // T(-offset) * motion * T(offset) has the same position, scale and
        // rotation with its anchor shifted by -offset. This keeps the sampled
        // world placement and linked masks stable after the raster rebase.
        auto motion=properties.motion;
        if (shifted) for (auto& key:motion) {key.value.anchor.x-=left;key.value.anchor.y-=top;}
        DocumentEditor editor(draft_);
#if CONGREGATION_LAYER_SLICE_API
        if (rebasedVideo && !editor.insertVideoAsset(std::move(*rebasedVideo)).ok()) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
#endif
        for (auto& [old,asset]:rebased) {
            const auto replacement=asset.id;
            if (!editor.insertRasterAsset(replacement,std::move(asset.pixels)).ok()) {
                const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
            }
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (asset.nativeColor) {
                auto* inserted=findRasterAsset(draft_,replacement);
                if (!inserted) {restore_draft();bind();return fail("A rebased animation frame is unavailable");}
                inserted->nativeColor=std::move(asset.nativeColor);
            }
#endif
        }
        if (!rebased.empty() || rebaseVideo) {
            auto* current=findLayer(draft_,selected_);
            if (!current) {restore_draft();bind();return fail("The selected layer is unavailable");}
            const auto replace=[&](std::string& id) {const auto found=rebased.find(id);if (found!=rebased.end()) id=found->second.id;};
            if (auto* source=staticLayerSource(*current)) {
#if CONGREGATION_LAYER_SLICE_API
                if (rebaseVideo) source->assetId=newVideoId;
                else
#endif
                    replace(source->assetId);
            }
            for (auto& owner:draft_.frames) for (auto& key:owner.keyframes) if (key.layerId==selected_) replace(key.assetId);
            if (auto* dynamic=std::get_if<DynamicBitmapLayer>(current)) {
                for (auto& original:dynamic->originalFrames) replace(original.assetId);
                if (dynamic->sourceFootage) for (auto& id:dynamic->sourceFootage->frames) replace(id);
            }
#if CONGREGATION_LAYER_SLICE_API
            if (auto* currentVideo=std::get_if<VideoLayer>(current))
                for (auto& entry:currentVideo->playback.editedFrames) replace(entry.assetId);
#endif
        }
        if (!editor.setLayerTransform(selected_,transform).ok() ||
            (shifted && !motion.empty() && !editor.setLayerMotion(selected_,std::move(motion)).ok()) ||
            !editor.setLayerAppearance(selected_,std::move(appearance)).ok()) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
        std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
        const bool replaced=videoTarget ? replace_video_frame_bitmap(editor,frame,std::move(result),replacement
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                        ,std::move(nativeColor)
#endif
                                        ) :
#endif
            replace_frame_bitmap(editor,frame,std::move(result),replacement
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                  ,std::move(nativeColor)
#endif
                                  );
        if (!replaced) {
            const auto reason=error_;restore_draft();bind();return fail(reason);
        }
        for (const auto& [old,asset]:rebased) if (findAsset(draft_,old) && assetReferences(draft_,old).empty() &&
                                                   !editor.removeAsset(old).ok()) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
#if CONGREGATION_LAYER_SLICE_API
        if (rebaseVideo && findAsset(draft_,oldVideoId) && assetReferences(draft_,oldVideoId).empty() &&
            !editor.removeAsset(oldVideoId).ok()) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
#endif
        return commit(selected_,std::move(transition),{DocumentChangeKind::pixels,selected_,replacement,frame});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to transform selected pixels");
    }
}

// Mask pixels are scalar coverage, so their background and interpolation are
// handled independently from artwork color. Native mask bytes are copied
// unchanged wherever neither the source nor destination selection affects a
// pixel; all allocations and the final selection share the owner's budget.
bool Artwork::transform_fixed_selected_mask(FixedLayerTransform operation,FrameIndex frame,std::uint32_t background)
{
    if (draft_.canvasMode!=CanvasMode::Finite || frame>=draft_.timeline.frameCount)
        return fail("Selected mask transformation requires a finite canvas and valid frame");
    const auto* layer=findLayer(draft_,selected_);
    if (!layer || !layerProperties(*layer).appearance.rasterMask) return fail("The selected mask is unavailable");
    const auto properties=layerProperties(*layer);
    const auto mask=*properties.appearance.rasterMask;
    const auto* raster=findRasterAsset(draft_,mask.assetId);
    if (!raster || raster->pixels.width<=0 || raster->pixels.height<=0 || raster->scene3D)
        return fail("The selected mask raster is invalid");
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Structure)) return fail("The selected layer is locked");
    const auto selectedBounds=selection_bounds();
    if (!selectedBounds) return fail("The selection contains no pixels");
    const auto canvas=canvasRegion(draft_);
    try {
        AffineTransform base;
        if (mask.linkedToLayer) base=sampleLayerAt(draft_,*layer,frame).transform;
        else if (properties.artboardId) {
            const auto* board=findArtboard(draft_,*properties.artboardId);
            if (!board) return fail("The mask's artboard is unavailable");
            if (board->geometry) base=board->geometry->transform;
            else {base.translationX=board->region.origin.x;base.translationY=board->region.origin.y;}
        }
        const auto source=compose(base,mask.transform);const auto sourceInverse=inverse(source);
        if (!sourceInverse) return fail("The selected mask transform is invalid");
        AffineTransform world;
        switch (operation) {
        case FixedLayerTransform::rotate_180:world.m11=-1;world.m22=-1;break;
        case FixedLayerTransform::rotate_clockwise:world.m11=0;world.m21=-1;world.m12=1;world.m22=0;break;
        case FixedLayerTransform::rotate_counterclockwise:world.m11=0;world.m21=1;world.m12=-1;world.m22=0;break;
        case FixedLayerTransform::flip_horizontal:world.m11=-1;break;
        case FixedLayerTransform::flip_vertical:world.m22=-1;break;
        default:return fail("Unknown selected mask transform");
        }
        const auto cx=double(selectedBounds->origin.x)+selectedBounds->extent.width*.5;
        const auto cy=double(selectedBounds->origin.y)+selectedBounds->extent.height*.5;
        world.translationX=cx-world.m11*cx-world.m21*cy;
        world.translationY=cy-world.m12*cx-world.m22*cy;
        const auto local=compose(compose(*sourceInverse,world),source);const auto localInverse=inverse(local);
        if (!localInverse) return fail("The selected mask transform is invalid");
        LayerContentBounds localSelection;
        if (!include_world_rectangle(localSelection,*sourceInverse,selectedBounds->origin.x,selectedBounds->origin.y,
            double(selectedBounds->origin.x)+selectedBounds->extent.width,
            double(selectedBounds->origin.y)+selectedBounds->extent.height)) return fail("The mask selection is out of range");
        localSelection.left=std::max(0.,localSelection.left);localSelection.top=std::max(0.,localSelection.top);
        localSelection.right=std::min(double(raster->pixels.width),localSelection.right);
        localSelection.bottom=std::min(double(raster->pixels.height),localSelection.bottom);
        if (localSelection.right<=localSelection.left || localSelection.bottom<=localSelection.top)
            return fail("The selection does not intersect the mask");
        LayerContentBounds moved;
        if (!include_world_rectangle(moved,local,localSelection.left,localSelection.top,localSelection.right,localSelection.bottom))
            return fail("The transformed mask exceeds the supported coordinates");
        const auto left=std::floor(std::min(0.,moved.left)),top=std::floor(std::min(0.,moved.top));
        const auto right=std::ceil(std::max(double(raster->pixels.width),moved.right));
        const auto bottom=std::ceil(std::max(double(raster->pixels.height),moved.bottom));
        constexpr auto low=double(std::numeric_limits<std::int32_t>::min());
        constexpr auto high=double(std::numeric_limits<std::int32_t>::max());
        if (left<low || top<low || right>high || bottom>high || right-left>high || bottom-top>high ||
            right<=left || bottom<=top) return fail("The transformed mask exceeds the coordinate range");
        const int width=int(right-left),height=int(bottom-top);
        const auto sourceCount=std::uint64_t(raster->pixels.width)*raster->pixels.height;
        const auto count=std::uint64_t(width)*height,canvasCount=std::uint64_t(canvas.extent.width)*canvas.extent.height;
        unsigned nativeWidth=0;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (raster->nativeMask) {
            const auto depth=raster->nativeMask->depth;
            nativeWidth=depth==DocumentSampleDepth::U8 ? 1U : depth==DocumentSampleDepth::U16 ? 2U :
                        depth==DocumentSampleDepth::F32 ? 4U : 0U;
            if (!nativeWidth || sourceCount>std::numeric_limits<std::size_t>::max()/nativeWidth ||
                raster->nativeMask->samples.size()!=sourceCount*nativeWidth ||
                raster->nativeMask->preview!=raster->pixels.pixels) return fail("The native mask is invalid");
        }
#endif
        std::size_t required=0;
        if (sourceCount!=raster->pixels.pixels.size() || !charge(required,sourceCount,1,history_budget_) ||
            !charge(required,count,8+nativeWidth,history_budget_) || !charge(required,canvasCount,2,history_budget_) ||
            selection_->bytes()>history_budget_-required) return fail("Selected mask transformation exceeds the working budget");
        std::vector<std::uint8_t> amount(std::size_t(sourceCount),0);
        for (int y=0;y<raster->pixels.height;++y) for (int x=0;x<raster->pixels.width;++x) {
            const auto wx=source.m11*(x+.5)+source.m21*(y+.5)+source.translationX;
            const auto wy=source.m12*(x+.5)+source.m22*(y+.5)+source.translationY;
            amount[std::size_t(y)*raster->pixels.width+x]=selection_coverage(wx,wy);
        }
        if (std::none_of(amount.begin(),amount.end(),[](auto value){return value!=0;}))
            return fail("The selection does not cover the mask");
        std::optional<RasterMask> materialized;
        const RasterMask* selected=selection_->dense.get();
        if (selection_->tiled) {
            if (selection_->tiled->domain()!=canvas) return fail("Selection no longer matches the canvas");
            auto value=selection_->tiled->materialize(canvas);
            if (!value) return fail(value.error());
            materialized=std::move(*value);selected=&*materialized;
        }
        if (!selected || selected->extent!=canvas.extent || selected->alpha.size()!=canvasCount)
            return fail("Selection no longer matches the canvas");
        const auto valueAt=[&](std::size_t i)->std::optional<double> {
            const auto pixel=raster->pixels.pixels[i];
            if (mask.channel==MaskChannel::Alpha) return double(pixel>>24)/255.;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            if (raster->nativeMask) {
                const auto value=nativeMaskCoverageAt(*raster->nativeMask,i);
                return value;
            }
#endif
            return (0.2126*((pixel>>16)&255U)+0.7152*((pixel>>8)&255U)+0.0722*(pixel&255U))/255.;
        };
        const bool aligned=integer(local.m11)&&integer(local.m12)&&integer(local.m21)&&integer(local.m22)&&
            integer(local.translationX)&&integer(local.translationY) &&
            std::abs(std::abs(local.m11)+std::abs(local.m21)-1)<1e-9 &&
            std::abs(std::abs(local.m12)+std::abs(local.m22)-1)<1e-9;
        const auto sampling=aligned ? TransformInterpolation::Nearest : TransformInterpolation::Bilinear;
        const auto backgroundGray=(0.2126*((background>>16)&255U)+0.7152*((background>>8)&255U)+0.0722*(background&255U))/255.;
        const auto expanded=left!=0 || top!=0 || width!=raster->pixels.width || height!=raster->pixels.height;
        const auto outside=mask.outsideCoverage;
        const auto quantizedOutside=nativeWidth==2 && mask.channel==MaskChannel::Luminance ? std::round(outside*65535.)/65535. :
            nativeWidth==4 && mask.channel==MaskChannel::Luminance ? double(static_cast<float>(outside)) : std::round(outside*255.)/255.;
        if (expanded && quantizedOutside!=outside) return fail("Mask exterior coverage cannot be retained at this sample depth");
        RasterLayer result=makeRasterLayer(width,height,0);
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        NativeMaskCoverage native;
        if (nativeWidth) {native.depth=raster->nativeMask->depth;native.samples.resize(std::size_t(count)*nativeWidth);}
#endif
        const auto writeNative=[&](std::size_t i,double value) {
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            if (nativeWidth) {
                const auto bits=nativeWidth==1 ? std::uint32_t(std::lround(value*255.)) :
                    nativeWidth==2 ? std::uint32_t(std::lround(value*65535.)) :
                    std::bit_cast<std::uint32_t>(static_cast<float>(value));
                for (unsigned b=0;b<nativeWidth;++b) native.samples[i*nativeWidth+b]=std::uint8_t(bits>>(8*b));
            }
#else
            (void)i;(void)value;
#endif
        };
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const auto index=std::size_t(y)*width+x;
            const auto tx=std::int64_t(left)+x,ty=std::int64_t(top)+y;
            const bool inside=tx>=0 && ty>=0 && tx<raster->pixels.width && ty<raster->pixels.height;
            std::size_t originalIndex=0;double old=outside,clearAmount=0;
            if (inside) {
                originalIndex=std::size_t(ty)*raster->pixels.width+std::size_t(tx);
                const auto value=valueAt(originalIndex);if (!value) return fail("The mask contains invalid coverage");
                old=*value;clearAmount=double(amount[originalIndex])/255.;
                result.pixels[index]=raster->pixels.pixels[originalIndex];
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (nativeWidth) std::copy_n(raster->nativeMask->samples.data()+originalIndex*nativeWidth,nativeWidth,
                                             native.samples.data()+index*nativeWidth);
#endif
            } else {
                const auto gray=std::uint32_t(std::lround(outside*255.));
                result.pixels[index]=mask.channel==MaskChannel::Alpha ? gray<<24 : 0xff000000U|gray*0x010101U;
                writeNative(index,mask.channel==MaskChannel::Alpha ? 0. : outside);
            }
            const auto sx=localInverse->m11*(double(tx)+.5)+localInverse->m21*(double(ty)+.5)+localInverse->translationX;
            const auto sy=localInverse->m12*(double(tx)+.5)+localInverse->m22*(double(ty)+.5)+localInverse->translationY;
            if (!std::isfinite(sx) || !std::isfinite(sy)) return fail("The transformed mask coordinates are invalid");
            double coverage=0,color=0;bool invalid=false;
            const auto accumulate=[&](double px,double py,double weight) {
                if (weight<=0 || px<0 || py<0 || px>=raster->pixels.width || py>=raster->pixels.height) return;
                const auto at=std::size_t(py)*raster->pixels.width+std::size_t(px);
                const auto amountValue=double(amount[at])/255.*weight;
                if (!amountValue) return;
                const auto value=valueAt(at);if (!value) {invalid=true;return;}
                coverage+=amountValue;color+=*value*amountValue;
            };
            if (aligned) accumulate(std::floor(sx),std::floor(sy),1);
            else {
                const auto px=std::floor(sx-.5),py=std::floor(sy-.5),fx=sx-.5-px,fy=sy-.5-py;
                accumulate(px,py,(1-fx)*(1-fy));accumulate(px+1,py,fx*(1-fy));
                accumulate(px,py+1,(1-fx)*fy);accumulate(px+1,py+1,fx*fy);
            }
            if (invalid) return fail("The mask contains invalid coverage");
            if (!clearAmount && coverage<=0) continue;
            const auto cleared=old+(backgroundGray-old)*clearAmount;
            const auto value=std::clamp(color+cleared*(1-std::clamp(coverage,0.,1.)),0.,1.);
            auto gray=std::uint32_t(std::lround(value*255.));
            if (mask.channel==MaskChannel::Alpha) result.pixels[index]=(result.pixels[index]&0x00ffffffU)|(gray<<24);
            else {
                writeNative(index,value);
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (nativeWidth) {
                    const auto stored=nativeMaskCoverageAt(native,index);
                    if (!stored) return fail("The transformed native mask is invalid");
                    gray=std::uint32_t(std::lround(*stored*255.));
                }
#endif
                result.pixels[index]=(result.pixels[index]&0xff000000U)|gray*0x010101U;
            }
        }
        RasterSelectionData selectionInput{{{canvas.origin.x,canvas.origin.y},canvas.extent.width,canvas.extent.height},selected->alpha};
        auto selectionOutput=SelectionTransformSession{}.execute(selectionInput,mapping(world),selectionInput.bounds,sampling);
        if (!selectionOutput) return fail("Cannot transform the selection boundary");
        auto next=std::make_shared<SelectionValue>();
        next->dense=std::make_shared<RasterMask>(RasterMask{canvas.extent,std::move(selectionOutput->alpha)});
        bool changed=expanded || result.pixels!=raster->pixels.pixels;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (nativeWidth) {
            native.preview=result.pixels;
            changed=changed || native.samples!=raster->nativeMask->samples;
        }
#endif
        if (!changed) return change_selection_value(std::move(next));
        SelectionTransition transition{selection_,std::move(next)};
        auto appearance=properties.appearance;
        auto& target=*appearance.rasterMask;
        const auto old=target.assetId,replacement=uuid(),key=selected_;
        target.assetId=replacement;
        target.transform.translationX+=target.transform.m11*left+target.transform.m21*top;
        target.transform.translationY+=target.transform.m12*left+target.transform.m22*top;
        DocumentEditor editor(draft_);
        if (!editor.insertRasterAsset(replacement,std::move(result)).ok()) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (nativeWidth) {
            auto* inserted=findRasterAsset(draft_,replacement);
            if (!inserted) {restore_draft();bind();return fail("The transformed mask is unavailable");}
            inserted->nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(native));
        }
#endif
        if (!editor.setLayerAppearance(key,std::move(appearance)).ok() ||
            (findAsset(draft_,old) && assetReferences(draft_,old).empty() && !editor.removeAsset(old).ok())) {
            const auto reason=editor.lastResult().message;restore_draft();bind();return fail(reason);
        }
        return commit(key,std::move(transition),{DocumentChangeKind::pixels,key,replacement,frame});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to transform the selected mask");
    }
}
} // namespace congregation::native

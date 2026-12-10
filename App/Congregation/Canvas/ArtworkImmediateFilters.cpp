#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#include <iiColorManager/NativeColorSamples.h>
#include <iiColorManager/NativeLayerConversion.h>
#endif
#include <iiGraphicAdjust>
#include <Shared/Data.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Dispatch is pure over the caller-owned image; the returned image owns its
// pixels and never observes document state or performs file I/O.
[[nodiscard]] iiGraphicAdjust::Result<iiGraphicAdjust::Image> evaluate_filter(
    ImmediateRasterFilter operation, iiGraphicAdjust::ImageView image)
{
    using F = ImmediateRasterFilter;
    switch (operation) {
    case F::sharpen: return iiGraphicAdjust::filterSharpen(image);
    case F::sharpen_more: return iiGraphicAdjust::sharpenMore(image);
    case F::sharpen_edges: return iiGraphicAdjust::sharpenEdges(image);
    case F::average: return iiGraphicAdjust::average(image);
    case F::blur: return iiGraphicAdjust::blur(image);
    case F::blur_more: return iiGraphicAdjust::blurMore(image);
    case F::despeckle: return iiGraphicAdjust::despeckle(image);
    case F::facet: return iiGraphicAdjust::facet(image);
    case F::fragment: return iiGraphicAdjust::fragment(image);
    case F::find_edges: return iiGraphicAdjust::findEdges(image);
    case F::solarize: return iiGraphicAdjust::solarize(image);
    case F::ntsc_colors: return iiGraphicAdjust::ntscColors(image);
    case F::invert: return iiGraphicAdjust::invert(image);
    case F::desaturate: return iiGraphicAdjust::desaturate(image);
    case F::remove_black_matte:
    case F::remove_white_matte: {
        // The SDK unmixes in linear sRGB. The source alpha is the subject
        // coverage; hidden RGB and fully opaque pixels remain untouched.
        const float matte = operation == F::remove_white_matte ? 1.0F : 0.0F;
        iiGraphicAdjust::Image background{image.width, image.height,
            std::vector<iiGraphicAdjust::Rgba>(image.pixels.size(), {matte, matte, matte, 1.0F})};
        iiGraphicAdjust::Mask coverage{image.width, image.height, {}};
        coverage.coverage.reserve(image.pixels.size());
        for (const auto& pixel : image.pixels) coverage.coverage.push_back(pixel.a);
        const iiGraphicAdjust::objects::ColorDecontaminationPass pass{.amount = 1, .minimumCoverage = 1.0 / 255.0};
        return pass.execute(image, background.view(), coverage.view());
    }
    }
    return std::unexpected(iiGraphicAdjust::Error{iiGraphicAdjust::ErrorCode::InvalidParameter, "Unknown filter"});
}
[[nodiscard]] bool valid_filter(ImmediateRasterFilter operation) noexcept {
    using F = ImmediateRasterFilter;
    switch (operation) {
    case F::sharpen: case F::sharpen_more: case F::sharpen_edges: case F::average:
    case F::blur: case F::blur_more: case F::despeckle: case F::facet:
    case F::fragment: case F::find_edges: case F::solarize: case F::ntsc_colors:
    case F::remove_black_matte: case F::remove_white_matte: case F::invert: case F::desaturate: return true;
    }
    return false;
}

// Evaluate one detached grayscale image and its document-space selection.
// This common path keeps layer and group mask filters on identical algorithms;
// the caller owns every buffer and is responsible for publishing the result.
[[nodiscard]] iiGraphicAdjust::Result<iiGraphicAdjust::Image> evaluate_mask_filter(
    const iiGraphicAdjust::Image& image,const iiGraphicAdjust::Mask& selected,
    ImmediateRasterFilter operation,const CloudRenderRequest* clouds,
    std::optional<std::size_t> defringeWidth,std::optional<EqualizeTarget> equalizeTarget,
    std::optional<AutoAdjustment> automatic,std::size_t maximumPixels)
{
    if (automatic) {
        auto analysis=image;
        for (std::size_t i=0;i<analysis.pixels.size();++i) analysis.pixels[i].a=selected.coverage[i];
        const iiGraphicAdjust::AutoToneOptions options{.blackClip=.001,.whiteClip=.001};
        return *automatic==AutoAdjustment::tone ? iiGraphicAdjust::autoLevels(analysis.view(),options) :
               *automatic==AutoAdjustment::contrast ? iiGraphicAdjust::autoContrast(analysis.view(),options) :
                                                      iiGraphicAdjust::autoColor(analysis.view(),options);
    }
    if (equalizeTarget)
        return iiGraphicAdjust::objects::EqualizeSelectionPass{}.execute(image.view(),selected.view());
    if (defringeWidth)
        return iiGraphicAdjust::objects::DefringePass{*defringeWidth,maximumPixels}.execute(image.view());
    if (clouds) {
        const auto rgba=[](std::uint32_t pixel) {
            return iiGraphicAdjust::Rgba{float((pixel>>16)&255U)/255.F,float((pixel>>8)&255U)/255.F,
                float(pixel&255U)/255.F,float(pixel>>24)/255.F};
        };
        const iiGraphicAdjust::CloudsOptions options{rgba(clouds->foreground_argb),rgba(clouds->background_argb),clouds->seed};
        return clouds->kind==CloudRenderKind::clouds ? iiGraphicAdjust::clouds(image.view(),options) :
                                                     iiGraphicAdjust::differenceClouds(image.view(),options);
    }
    if (operation==ImmediateRasterFilter::average) {
        long double sum=0,mass=0;
        for (std::size_t i=0;i<image.pixels.size();++i) {
            sum+=image.pixels[i].r*selected.coverage[i];mass+=selected.coverage[i];
        }
        auto result=image;
        if (mass>0) for (auto& pixel:result.pixels) pixel.r=pixel.g=pixel.b=static_cast<float>(sum/mass);
        return result;
    }
    return evaluate_filter(operation,image.view());
}

// Blend straight-alpha pixels in premultiplied space. A zero-alpha result
// retains the original hidden color, and an alpha lock retains the source
// coverage. This pure helper owns no image, document, or external state.
[[nodiscard]] std::uint32_t blend_filter_pixel(std::uint32_t before, std::uint32_t after,
                                                unsigned amount, bool alpha_locked) noexcept {
    if (!amount) return before;
    const unsigned original_alpha = before >> 24;
    const unsigned filtered_alpha = alpha_locked ? original_alpha : after >> 24;
    const unsigned alpha_mass = original_alpha * (255U - amount) + filtered_alpha * amount;
    const unsigned alpha = (alpha_mass + 127U) / 255U;
    if (!alpha) return before & 0x00ffffffU;
    const auto channel = [&](unsigned shift) {
        const unsigned original_channel = (before >> shift) & 255U;
        const unsigned filtered_channel = (after >> shift) & 255U;
        const unsigned weighted = original_channel * original_alpha * (255U - amount) +
                                  filtered_channel * filtered_alpha * amount;
        return (weighted + alpha_mass / 2U) / alpha_mass;
    };
    return (alpha << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0);
}

#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
// Filter a detached native raster using floating-point working samples rather
// than its RGB8 preview. The caller supplies selection, ICC bytes, colors,
// random seed and memory limits. Unaffected source channel bytes are copied
// exactly, and output alpha and its display preview are synchronized.
std::expected<RasterAsset,std::string> filter_native_raster(const DocumentColorEncoding& encoding,
    const RasterAsset& original,std::span<const std::uint8_t> selection,ImmediateRasterFilter operation,
    const CloudRenderRequest* clouds,std::optional<std::size_t> defringeWidth,
    std::optional<EqualizeTarget> equalizeTarget,bool alphaLocked,std::size_t maximumBytes)
{
    try {
        using CM=iiColorManager::DocumentColorMode;using CD=iiColorManager::NativeSampleDepth;
        using I=iiColorManager::RenderingIntent;
        if (!original.nativeColor || original.scene3D || original.pixels.width<=0 || original.pixels.height<=0 ||
            original.nativeColor->preview!=original.pixels.pixels || selection.size()!=original.pixels.pixels.size() || !maximumBytes)
            return std::unexpected("Invalid native filter source");
        const auto mode=encoding.model==DocumentColorModel::Rgb ? std::optional{CM::Rgb} :
            encoding.model==DocumentColorModel::Gray ? std::optional{CM::Gray} :
            encoding.model==DocumentColorModel::Cmyk ? std::optional{CM::Cmyk} :
            encoding.model==DocumentColorModel::Lab ? std::optional{CM::Lab} : std::nullopt;
        const auto channels=documentColorChannels(encoding);
        const auto bytes=encoding.depth==DocumentSampleDepth::U8 ? 1U : encoding.depth==DocumentSampleDepth::U16 ? 2U :
                         encoding.depth==DocumentSampleDepth::F32 ? 4U : 0U;
        const auto count=selection.size();
        if (!mode || !channels || !bytes || count>16000000 || count>maximumBytes/256 ||
            count>std::numeric_limits<std::size_t>::max()/std::size_t(channels+1)/bytes)
            return std::unexpected("Native filter mode or working budget is unsupported");
        const auto oldStride=std::size_t(channels+unsigned(original.nativeColor->alpha))*bytes;
        if (original.nativeColor->samples.size()!=count*oldStride)
            return std::unexpected("The native filter source has invalid channel storage");
        const auto depth=static_cast<CD>(static_cast<unsigned>(encoding.depth));
        const auto intent=encoding.intent==DocumentRenderingIntent::Perceptual ? I::Perceptual :
            encoding.intent==DocumentRenderingIntent::Saturation ? I::Saturation :
            encoding.intent==DocumentRenderingIntent::Absolute ? I::AbsoluteColorimetric : I::RelativeColorimetric;
        iiColorManager::ProfileData working{encoding.working.id,encoding.working.bytes};
        iiColorManager::ProfileData display{encoding.preview.id,encoding.preview.bytes};
        iiColorManager::NativeColorSamples source{std::uint32_t(original.pixels.width),std::uint32_t(original.pixels.height),
            *mode,depth,original.nativeColor->alpha,original.nativeColor->samples};
        auto decoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Decode,
            &source,nullptr,depth,false,count,maximumBytes});
        if (!decoded || !decoded->image) return std::unexpected(decoded ? "Native filter decoding returned no image" : decoded.error().message);
        auto process=std::move(*decoded->image);
        if (*mode==CM::Cmyk || *mode==CM::Lab) {
            auto converted=iiColorManager::IccColorTransform{}.execute({std::move(process),working,display,CM::Rgb,intent,encoding.blackPointCompensation});
            if (!converted) return std::unexpected(converted.error().message);
            process=std::move(*converted);
        }
        iiGraphicAdjust::Image input{std::size_t(original.pixels.width),std::size_t(original.pixels.height),
                                    std::vector<iiGraphicAdjust::Rgba>(count)};
        iiGraphicAdjust::Mask selected{input.width,input.height,std::vector<float>(count)};
        for (std::size_t i=0;i<count;++i) {
            const auto alpha=process.alpha.empty() ? 1. : process.alpha[i];
            const auto r=process.samples[i*process.channels];
            const auto g=process.channels==1 ? r : process.samples[i*process.channels+1];
            const auto b=process.channels==1 ? r : process.samples[i*process.channels+2];
            if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) || r<0 || g<0 || b<0 || r>1 || g>1 || b>1)
                return std::unexpected("This filter requires an in-range native color image");
            input.pixels[i]={float(r),float(g),float(b),float(alpha)};selected.coverage[i]=float(selection[i])/255.F;
        }
        iiGraphicAdjust::Result<iiGraphicAdjust::Image> filtered=std::unexpected(
            iiGraphicAdjust::Error{iiGraphicAdjust::ErrorCode::InvalidParameter,"Unknown native filter"});
        if (equalizeTarget) filtered=iiGraphicAdjust::objects::EqualizeSelectionPass{}.execute(input.view(),selected.view());
        else if (defringeWidth)
            filtered=iiGraphicAdjust::objects::DefringePass{*defringeWidth,maximumBytes/sizeof(std::uint32_t)}.execute(input.view());
        else if (clouds) {
            const auto rgba=[](std::uint32_t p) {return iiGraphicAdjust::Rgba{float((p>>16)&255U)/255.F,
                float((p>>8)&255U)/255.F,float(p&255U)/255.F,float(p>>24)/255.F};};
            const iiGraphicAdjust::CloudsOptions options{rgba(clouds->foreground_argb),rgba(clouds->background_argb),clouds->seed};
            filtered=clouds->kind==CloudRenderKind::clouds ? iiGraphicAdjust::clouds(input.view(),options) :
                                                            iiGraphicAdjust::differenceClouds(input.view(),options);
        } else if (operation==ImmediateRasterFilter::average) {
            std::array<long double,3> sum{};long double mass=0;
            for (std::size_t i=0;i<count;++i) {
                const auto weight=double(input.pixels[i].a)*selected.coverage[i];mass+=weight;
                sum[0]+=input.pixels[i].r*weight;sum[1]+=input.pixels[i].g*weight;sum[2]+=input.pixels[i].b*weight;
            }
            filtered=input;
            if (mass>0) for (auto& p:filtered->pixels) {p.r=float(sum[0]/mass);p.g=float(sum[1]/mass);p.b=float(sum[2]/mass);}
        } else filtered=evaluate_filter(operation,input.view());
        if (!filtered || filtered->pixels.size()!=count)
            return std::unexpected(filtered ? "Native filter returned an invalid image" : std::string(filtered.error().message));
        std::vector<std::uint8_t> changed(count);bool any=false,hasAlpha=original.nativeColor->alpha;
        if (*mode==CM::Gray) {process.mode=CM::Gray;process.channels=1;process.samples.resize(count);}
        else {process.mode=CM::Rgb;process.channels=3;process.samples.resize(count*3);}
        process.alpha.resize(count);
        for (std::size_t i=0;i<count;++i) {
            const auto& before=input.pixels[i];const auto& after=filtered->pixels[i];
            const auto amount=equalizeTarget && *equalizeTarget==EqualizeTarget::entire_layer ? 1. : double(selected.coverage[i]);
            const auto nextAlpha=alphaLocked ? double(before.a) : double(after.a);
            const auto alpha=double(before.a)*(1-amount)+nextAlpha*amount;
            if (!std::isfinite(alpha) || alpha<0 || alpha>1) return std::unexpected("Native filter returned invalid alpha");
            const auto blend=[&](float a,float b) {
                return alpha>0 ? (double(a)*before.a*(1-amount)+double(b)*nextAlpha*amount)/alpha : double(a);
            };
            const auto r=blend(before.r,after.r),g=blend(before.g,after.g),b=blend(before.b,after.b);
            if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b) ||
                r<0 || g<0 || b<0 || r>1 || g>1 || b>1)
                return std::unexpected("Native filter returned out-of-range color");
            changed[i]=amount>0 && (before!=after) && (alpha!=before.a || r!=before.r || g!=before.g || b!=before.b);
            any|=bool(changed[i]);hasAlpha=hasAlpha || alpha!=1.;process.alpha[i]=alpha;
            if (process.channels==1) process.samples[i]=.2126*r+.7152*g+.0722*b;
            else {process.samples[3*i]=r;process.samples[3*i+1]=g;process.samples[3*i+2]=b;}
        }
        if (!any) return original;
        if (*mode==CM::Cmyk || *mode==CM::Lab) {
            auto converted=iiColorManager::IccColorTransform{}.execute({std::move(process),display,working,*mode,intent,encoding.blackPointCompensation});
            if (!converted) return std::unexpected(converted.error().message);
            process=std::move(*converted);
        }
        auto encoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Encode,
            nullptr,&process,depth,hasAlpha,count,maximumBytes});
        if (!encoded || !encoded->native) return std::unexpected(encoded ? "Native filter encoding returned no samples" : encoded.error().message);
        const auto stride=std::size_t(channels+unsigned(hasAlpha))*bytes;
        if (encoded->native->bytes.size()!=count*stride) return std::unexpected("Native filter output storage is invalid");
        auto values=std::move(encoded->native->bytes);
        for (std::size_t i=0;i<count;++i) {
            if (!changed[i]) {
                std::copy_n(original.nativeColor->samples.data()+i*oldStride,std::size_t(channels)*bytes,values.data()+i*stride);
                if (hasAlpha) {
                    if (original.nativeColor->alpha)
                        std::copy_n(original.nativeColor->samples.data()+i*oldStride+std::size_t(channels)*bytes,bytes,
                                    values.data()+i*stride+std::size_t(channels)*bytes);
                    else {
                        const auto opaque=bytes==1 ? 0xffU : bytes==2 ? 0xffffU : std::bit_cast<std::uint32_t>(1.F);
                        for (unsigned b=0;b<bytes;++b) values[i*stride+std::size_t(channels)*bytes+b]=std::uint8_t(opaque>>(8*b));
                    }
                }
            } else if (alphaLocked && original.nativeColor->alpha)
                std::copy_n(original.nativeColor->samples.data()+i*oldStride+std::size_t(channels)*bytes,bytes,
                            values.data()+i*stride+std::size_t(channels)*bytes);
        }
        iiColorManager::NativeColorLayer layer{"native-filter",{source.width,source.height,*mode,depth,hasAlpha,values}};
        auto preview=iiColorManager::convertNativeLayers({std::span{&layer,1},*mode,depth,CM::Rgb,CD::U8,
            &working,&display,intent,encoding.blackPointCompensation,1,count,maximumBytes/2,true});
        if (!preview) return std::unexpected(preview.error().message);
        const auto& rgba=preview->front().samples.bytes;const auto previewStride=hasAlpha ? 4U : 3U;
        if (rgba.size()!=count*previewStride) return std::unexpected("Native filter preview is invalid");
        RasterAsset result;result.id=original.id;result.pixels=original.pixels;
        for (std::size_t i=0;i<count;++i) if (changed[i]) {
            const auto at=i*previewStride;const auto alpha=hasAlpha ? std::uint32_t(rgba[at+3]) : 255U;
            result.pixels.pixels[i]=(alpha<<24)|(std::uint32_t(rgba[at])<<16)|(std::uint32_t(rgba[at+1])<<8)|rgba[at+2];
        }
        NativeRasterColor native{hasAlpha,std::move(values),result.pixels.pixels};
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native filtering");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
#endif
} // namespace

// Keep the established sharpening entry point while sharing the same detached
// raster transaction and ownership rules with all immediate filters.
bool Artwork::sharpen(SharpenFilter operation, FrameIndex frame)
{
    switch (operation) {
    case SharpenFilter::sharpen: return apply_immediate_filter(ImmediateRasterFilter::sharpen, frame);
    case SharpenFilter::more: return apply_immediate_filter(ImmediateRasterFilter::sharpen_more, frame);
    case SharpenFilter::edges: return apply_immediate_filter(ImmediateRasterFilter::sharpen_edges, frame);
    }
    return fail("Unknown immediate sharpening");
}

// All buffers are detached until the owner publishes one file/history edit.
// Selection and document lifetimes are owned and serialized by the caller.
bool Artwork::render_clouds(const CloudRenderRequest& request, FrameIndex frame)
{
    if (request.kind != CloudRenderKind::clouds && request.kind != CloudRenderKind::difference_clouds)
        return fail("Unknown cloud rendering operation");
    return apply_filter_transaction(ImmediateRasterFilter::average, frame, &request);
}

bool Artwork::apply_immediate_filter(ImmediateRasterFilter operation, FrameIndex frame)
{
    return apply_filter_transaction(operation, frame, nullptr);
}

bool Artwork::defringe_layer(std::size_t width, FrameIndex frame)
{
    if (!width || width>255) return fail("Enter a defringe width from 1 to 255 pixels");
    return apply_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,width);
}

bool Artwork::equalize_image(EqualizeTarget target, FrameIndex frame)
{
    if (target != EqualizeTarget::selected_area && target != EqualizeTarget::entire_layer)
        return fail("Unknown Equalize target");
    return apply_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,std::nullopt,target);
}

// The owner reads only the selected channel and borrows the mask through this
// call. Processing uses normalized floating-point gray, so U16/F32 mask
// samples need not be quantized through their RGB8 presentation. The detached
// asset and appearance are committed together; other references keep the old
// mask and the independent channel remains unchanged.
bool Artwork::apply_mask_filter_transaction(ImmediateRasterFilter operation,FrameIndex frame,
    const CloudRenderRequest* clouds,std::optional<std::size_t> defringeWidth,
    std::optional<EqualizeTarget> equalizeTarget,std::optional<AutoAdjustment> automatic)
{
    const auto* layer=findLayer(draft_,selected_);
    if (!layer || !layerProperties(*layer).appearance.rasterMask) return fail("The selected layer mask is unavailable");
    const auto properties=layerProperties(*layer);const auto mask=*properties.appearance.rasterMask;
    const auto* original=findRasterAsset(draft_,mask.assetId);
    if (!original || original->scene3D || original->pixels.width<=0 || original->pixels.height<=0 ||
        std::uint64_t(original->pixels.width)*original->pixels.height!=original->pixels.pixels.size())
        return fail("The selected layer mask is invalid");
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Structure))
        return fail("The selected layer mask is locked");
    const auto count=original->pixels.pixels.size();
    if (!count || count>history_budget_/64 || count>64ULL*1024*1024)
        return fail("The selected mask exceeds the filter budget");
    if (selection_ && ((selection_->dense && selection_->dense->extent!=draft_.extent) ||
        (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent}) ||
        (!selection_->dense && !selection_->tiled)))
        return fail("Selection no longer matches the canvas");
    try {
        const auto compose=[](const AffineTransform& a,const AffineTransform& b) {
            return AffineTransform{a.m11*b.m11+a.m21*b.m12,a.m12*b.m11+a.m22*b.m12,
                a.m11*b.m21+a.m21*b.m22,a.m12*b.m21+a.m22*b.m22,
                a.m11*b.translationX+a.m21*b.translationY+a.translationX,
                a.m12*b.translationX+a.m22*b.translationY+a.translationY};
        };
        AffineTransform base;
        if (mask.linkedToLayer) base=sampleLayerAt(draft_,*layer,frame).transform;
        else if (properties.artboardId) {
            const auto* board=findArtboard(draft_,*properties.artboardId);
            if (!board) return fail("The mask artboard is unavailable");
            if (board->geometry) base=board->geometry->transform;
            else {base.translationX=board->region.origin.x;base.translationY=board->region.origin.y;}
        }
        const auto t=compose(base,mask.transform);
        const auto determinant=t.m11*t.m22-t.m12*t.m21;
        if (!std::isfinite(determinant) || determinant==0 || !std::isfinite(t.translationX) || !std::isfinite(t.translationY))
            return fail("The mask transform is invalid");
        const auto width=std::size_t(original->pixels.width),height=std::size_t(original->pixels.height);
        iiGraphicAdjust::Image image{width,height,std::vector<iiGraphicAdjust::Rgba>(count)};
        iiGraphicAdjust::Mask selected{width,height,std::vector<float>(count)};
        const auto canvas=active_canvas_region();
        for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
            const auto i=y*width+x;const auto pixel=original->pixels.pixels[i];double gray=double(pixel>>24)/255.;
            if (mask.channel==MaskChannel::Luminance) {
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (original->nativeMask) {
                    const auto value=nativeMaskCoverageAt(*original->nativeMask,i);
                    if (!value) return fail("The native mask coverage is invalid");
                    gray=*value;
                } else
#endif
                    gray=(.2126*((pixel>>16)&255U)+.7152*((pixel>>8)&255U)+.0722*(pixel&255U))/255.;
            }
            const auto value=static_cast<float>(gray);image.pixels[i]={value,value,value,1};
            const auto wx=t.m11*(double(x)+.5)+t.m21*(double(y)+.5)+t.translationX;
            const auto wy=t.m12*(double(x)+.5)+t.m22*(double(y)+.5)+t.translationY;
            selected.coverage[i]=!selection_ ? 1.F : std::isfinite(wx) && std::isfinite(wy) &&
                wx>=canvas.origin.x && wy>=canvas.origin.y && wx<double(canvas.origin.x)+canvas.extent.width &&
                wy<double(canvas.origin.y)+canvas.extent.height ? float(selection_coverage(wx,wy))/255.F : 0.F;
        }
        auto filtered=evaluate_mask_filter(image,selected,operation,clouds,defringeWidth,equalizeTarget,
                                           automatic,history_budget_/sizeof(std::uint32_t));
        if (!filtered) return fail(std::string(filtered.error().message));
        if (filtered->pixels.size()!=count) return fail("The mask filter returned invalid dimensions");
        RasterLayer output=original->pixels;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        std::optional<NativeMaskCoverage> native;
        unsigned bytes=0;
        if (original->nativeMask) {
            native=*original->nativeMask;
            bytes=native->depth==DocumentSampleDepth::U8 ? 1U : native->depth==DocumentSampleDepth::U16 ? 2U :
                  native->depth==DocumentSampleDepth::F32 ? 4U : 0U;
            if (!bytes || native->samples.size()!=count*bytes || native->preview!=original->pixels.pixels)
                return fail("The native mask samples are invalid");
        }
#endif
        for (std::size_t i=0;i<count;++i) {
            const auto amount=equalizeTarget && *equalizeTarget==EqualizeTarget::entire_layer ? 1.F : selected.coverage[i];
            if (!amount) continue;
            const auto& value=filtered->pixels[i];
            const auto gray=.2126*value.r+.7152*value.g+.0722*value.b;
            if (!std::isfinite(gray)) return fail("The mask filter returned an invalid value");
            const auto mixed=std::clamp(double(image.pixels[i].r)+(gray-double(image.pixels[i].r))*amount,0.,1.);
            if (std::abs(mixed-double(image.pixels[i].r))<=1e-12) continue;
            const auto channel=std::uint32_t(std::lround(mixed*255.));
            if (mask.channel==MaskChannel::Alpha) output.pixels[i]=(output.pixels[i]&0x00ffffffU)|(channel<<24);
            else {
                auto quantized=channel;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (native) {
                    const auto bits=bytes==1 ? std::uint32_t(std::lround(mixed*255.)) :
                        bytes==2 ? std::uint32_t(std::lround(mixed*65535.)) :
                        std::bit_cast<std::uint32_t>(static_cast<float>(mixed));
                    for (unsigned b=0;b<bytes;++b) native->samples[i*bytes+b]=std::uint8_t(bits>>(8*b));
                    const auto stored=nativeMaskCoverageAt(*native,i);
                    if (!stored) return fail("The filtered native mask is invalid");
                    quantized=std::uint32_t(std::lround(*stored*255.));
                }
#endif
                output.pixels[i]=(output.pixels[i]&0xff000000U)|quantized*0x010101U;
            }
        }
        bool changed=output.pixels!=original->pixels.pixels;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (native) changed=changed || native->samples!=original->nativeMask->samples;
#endif
        if (!changed) {error_.clear();return true;}
        auto appearance=properties.appearance;const auto prior=mask.assetId,replacement=uuid(),key=selected_;
        appearance.rasterMask->assetId=replacement;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        if (native) native->preview=output.pixels;
#endif
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(replacement,std::move(output)).ok()) return false;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            if (native) {
                auto* inserted=findRasterAsset(draft_,replacement);
                if (!inserted) return false;
                inserted->nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(*native));
            }
#endif
            if (!editor.setLayerAppearance(key,std::move(appearance)).ok()) return false;
            return !findAsset(draft_,prior) || !assetReferences(draft_,prior).empty() || editor.removeAsset(prior).ok();
        },{DocumentChangeKind::pixels,key,replacement,frame});
    } catch (const std::bad_alloc&) {return fail("Insufficient memory for mask filtering");}
}

// The group owns a sparse, immutable mask rather than a raster asset. Work on
// a bounded detached image, interpret its inversion only for editing, then
// publish replacement coverage as a single document history entry. The owner
// serializes this call; neither projected child pixels nor selection are changed.
bool Artwork::apply_group_mask_filter_transaction(ImmediateRasterFilter operation,FrameIndex frame,
    const CloudRenderRequest* clouds,std::optional<std::size_t> defringeWidth,
    std::optional<EqualizeTarget> equalizeTarget,std::optional<AutoAdjustment> automatic)
{
    const auto* group=draft_.relations.groups.find(group_mask_edit_group_);
    if (!group || !group->mask || !group->mask->coverage)
        return fail("The selected group mask is unavailable");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,group->id);
    if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Structure) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected group mask is locked");
    auto ancestor=std::string_view(group->id);
    for (std::size_t depth=0;!ancestor.empty();++depth) {
        const auto* parent=draft_.relations.groups.find(ancestor);
        if (!parent || !parent->visible || depth>=draft_.relations.groups.groups().size())
            return fail("The selected group is hidden or its hierarchy is invalid");
        ancestor=parent->parentId;
    }
    if (frame>=draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (!clouds && !automatic && !equalizeTarget && !defringeWidth && !valid_filter(operation))
        return fail("Unknown immediate filter");
    const auto original=*group->mask;
    const auto domain=original.coverage->domain();
    if (domain.extent.width<=0 || domain.extent.height<=0 ||
        std::uint64_t(domain.extent.width)*std::uint64_t(domain.extent.height)>
            std::min<std::uint64_t>(64ULL*1024*1024,history_budget_/64))
        return fail("The selected group mask exceeds the filter budget");
    if (selection_ && ((selection_->dense && (selection_->dense->extent!=draft_.extent ||
                                               draft_.canvasMode!=CanvasMode::Finite)) ||
        (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent}) ||
        (!selection_->dense && !selection_->tiled))) return fail("Selection no longer matches the canvas");
    const auto& t=original.transform;
    const auto determinant=t.m11*t.m22-t.m12*t.m21;
    if (!std::isfinite(t.m11) || !std::isfinite(t.m12) || !std::isfinite(t.m21) || !std::isfinite(t.m22) ||
        !std::isfinite(t.translationX) || !std::isfinite(t.translationY) || !std::isfinite(determinant) || determinant==0)
        return fail("The group mask transform is invalid");
    try {
        auto coverage=original.coverage->materialize(domain);
        if (!coverage) return fail(coverage.error());
        const auto width=std::size_t(domain.extent.width),height=std::size_t(domain.extent.height);
        const auto count=width*height;
        iiGraphicAdjust::Image image{width,height,std::vector<iiGraphicAdjust::Rgba>(count)};
        iiGraphicAdjust::Mask selected{width,height,std::vector<float>(count)};
        for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
            const auto i=y*width+x;
            const auto value=float(original.inverted ? 255U-coverage->alpha[i] : coverage->alpha[i])/255.F;
            image.pixels[i]={value,value,value,1};
            const auto mx=double(domain.origin.x)+double(x)+.5,my=double(domain.origin.y)+double(y)+.5;
            const auto wx=t.m11*mx+t.m21*my+t.translationX,wy=t.m12*mx+t.m22*my+t.translationY;
            selected.coverage[i]=float(selection_coverage(wx,wy))/255.F;
        }
        auto filtered=evaluate_mask_filter(image,selected,operation,clouds,defringeWidth,equalizeTarget,
                                           automatic,history_budget_/sizeof(std::uint32_t));
        if (!filtered) return fail(std::string(filtered.error().message));
        if (filtered->pixels.size()!=count) return fail("The group mask filter returned invalid dimensions");
        bool changed=false;
        for (std::size_t i=0;i<count;++i) {
            const auto amount=equalizeTarget && *equalizeTarget==EqualizeTarget::entire_layer ? 1.F : selected.coverage[i];
            if (!amount) continue;
            const auto& value=filtered->pixels[i];
            const auto gray=.2126*value.r+.7152*value.g+.0722*value.b;
            if (!std::isfinite(gray)) return fail("The group mask filter returned an invalid value");
            const auto mixed=std::clamp(double(image.pixels[i].r)+(gray-double(image.pixels[i].r))*amount,0.,1.);
            const auto effective=unsigned(std::lround(mixed*255.));
            const auto raw=std::uint8_t(original.inverted ? 255U-effective : effective);
            changed=changed || raw!=coverage->alpha[i];coverage->alpha[i]=raw;
        }
        if (!changed) {error_.clear();return true;}
        TiledMaskPatch patch{domain.origin,std::move(*coverage)};
        TiledMaskLimits limits;limits.maximumDenseBytes=std::min(limits.maximumDenseBytes,history_budget_);
        auto replacement=original.coverage->patched(std::span<const TiledMaskPatch>(&patch,1),limits);
        if (!replacement || replacement->storage_bytes()>history_budget_)
            return fail(replacement ? "The group mask exceeds the undo budget" : replacement.error);
        auto mask=original;mask.coverage=std::make_shared<const TiledMask>(std::move(replacement.mask));
        auto relations=draft_.relations;const auto key=group->id;
        if (!relations.groups.setMask(key,std::move(mask))) return fail("Cannot replace the group mask");
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,key});
    } catch (const std::bad_alloc&) {return fail("Insufficient memory for group mask filtering");}
}

bool Artwork::apply_filter_transaction(ImmediateRasterFilter operation, FrameIndex frame,
                                       const CloudRenderRequest* clouds,
                                       std::optional<std::size_t> defringe_width,
                                       std::optional<EqualizeTarget> equalize_target)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before applying a filter");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (group_mask_selected())
        return apply_group_mask_filter_transaction(operation,frame,clouds,defringe_width,equalize_target);
    if (selected_nodes_include_group()) return fail("Select an individual layer before applying a filter");
    if (layer_mask_selected()) return apply_mask_filter_transaction(operation,frame,clouds,defringe_width,equalize_target);
    if (multi_selection_anchor_ == selected_ && multi_selected_layers_.size() > 1)
        return fail("Select one raster layer for the filter");
    if (!clouds && !valid_filter(operation)) return fail("Unknown immediate filter");
    const auto* selected = findLayer(draft_, selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                      !std::holds_alternative<DynamicBitmapLayer>(*selected)
#if CONGREGATION_LAYER_SLICE_API
                      && !std::holds_alternative<VideoLayer>(*selected)
#endif
                      ))
        return fail("Select an editable bitmap layer");
    const auto& properties = layerProperties(*selected);
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Pixels) || hasLayerLock(locks, LayerLock::Structure))
        return fail("The selected layer is locked");
    auto group = draft_.relations.groups.groupOf(properties.id);
    std::size_t depth = 0;
    while (!group.empty()) {
        if (++depth > draft_.relations.groups.groups().size()) return fail("Invalid layer group");
        const auto* parent = draft_.relations.groups.find(group);
        if (!parent || !parent->visible) return fail("The selected layer group is hidden");
        group = parent->parentId;
    }
    const auto sample = sampleLayerAt(draft_, *selected, frame);
    const auto& t = sample.transform;
    const auto determinant = t.m11 * t.m22 - t.m12 * t.m21;
    if (!sample.visible || !std::isfinite(determinant) || determinant == 0 ||
        !std::isfinite(t.translationX) || !std::isfinite(t.translationY))
        return fail("The selected layer is hidden or has a degenerate transform");
    const auto* asset = resolveAssetAt(draft_, *selected, frame);
#if CONGREGATION_LAYER_SLICE_API
    const auto* video=std::get_if<VideoLayer>(selected);const bool videoTarget=video!=nullptr;
    const auto* bitmap=video ? videoFrameOverrideAt(draft_,*video,frame) : asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* sourcePixels=video ? resolveVideoFrameAt(draft_,*video,frame) : bitmap ? &bitmap->pixels : nullptr;
#else
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* sourcePixels=bitmap ? &bitmap->pixels : nullptr;
#endif
    if (!sourcePixels || (bitmap && (bitmap->scene3D || bitmap->nativeMask)))
        return fail("The filter requires a dense raster frame");
    const auto& original = *sourcePixels;
    if (original.width <= 0 || original.height <= 0 ||
        original.pixels.size() != std::uint64_t(original.width) * std::uint64_t(original.height))
        return fail("The selected raster has invalid dimensions");
    // These SDK operations need a whole-frame input so cloud frequency and
    // position do not restart at tile or selection boundaries. Bound the two
    // RGBA images plus the converted result before allocating any of them.
    constexpr std::size_t cloud_sdk_budget = 384U * 1024U * 1024U;
    constexpr std::size_t cloud_sdk_bytes_per_pixel = 2 * sizeof(iiGraphicAdjust::Rgba) + sizeof(std::uint32_t);
    if (clouds && original.pixels.size() > cloud_sdk_budget / cloud_sdk_bytes_per_pixel)
        return fail("The selected raster exceeds the cloud render memory budget");
    // Equalize needs one image-wide distribution. Bound all temporary pixel
    // representations before allocation rather than silently using tile-local
    // histograms or consulting a process-global memory limit.
    constexpr std::size_t equalize_bytes_per_pixel = 2*sizeof(iiGraphicAdjust::Rgba) +
                                                     sizeof(float) + 2*sizeof(std::uint32_t);
    if (equalize_target && original.pixels.size() > cloud_sdk_budget/equalize_bytes_per_pixel)
        return fail("The selected raster exceeds the Equalize memory budget");
    // The document owner already supplies this history budget. Use the same
    // maximum raster-pixel count for the detached SDK operation rather than
    // reading machine memory or retaining an implicit process-wide quota.
    const auto defringe_maximum_pixels=history_budget_/sizeof(std::uint32_t);
    if (defringe_width && (!defringe_maximum_pixels || original.pixels.size()>defringe_maximum_pixels))
        return fail("The selected raster exceeds the defringe work limit");
    const auto canvas = active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled)))
        return fail("Selection no longer matches the canvas");
    bool publication_started = false;
    try {
        const bool alpha_locked = hasLayerLock(locks, LayerLock::Transparency) ||
                                  (!clouds && operation == ImmediateRasterFilter::average);
        const auto width = std::size_t(original.width), height = std::size_t(original.height);
        const auto coverage_at = [&](std::size_t x, std::size_t y) -> unsigned {
            if (!selection_) return 255;
            const auto wx = t.m11 * (double(x) + .5) + t.m21 * (double(y) + .5) + t.translationX;
            const auto wy = t.m12 * (double(x) + .5) + t.m22 * (double(y) + .5) + t.translationY;
            return std::isfinite(wx) && std::isfinite(wy) &&
                wx >= canvas.origin.x && wy >= canvas.origin.y &&
                wx < double(canvas.origin.x) + canvas.extent.width &&
                wy < double(canvas.origin.y) + canvas.extent.height ? selection_coverage(wx, wy) : 0;
        };
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (bitmap && bitmap->nativeColor && !clouds && !defringe_width && !equalize_target &&
            (operation==ImmediateRasterFilter::invert || operation==ImmediateRasterFilter::desaturate)) {
            if (!draft_.colorEncoding) return fail("The native adjustment source has no working color encoding");
            if (original.pixels.size()>=history_budget_) return fail("The native adjustment exceeds its working budget");
            std::vector<std::uint8_t> coverage(original.pixels.size());
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x)
                coverage[y*width+x]=std::uint8_t(coverage_at(x,y));
            auto prepared=operation==ImmediateRasterFilter::invert
                ? prepare_native_invert(*draft_.colorEncoding,*bitmap,bitmap->id,coverage,history_budget_-coverage.size())
                : prepare_native_desaturate(*draft_.colorEncoding,*bitmap,bitmap->id,coverage,history_budget_-coverage.size());
            if (!prepared) return fail(prepared.error());
            if (!prepared->nativeColor) return fail("The native adjustment did not return its channels");
            if (prepared->nativeColor->samples==bitmap->nativeColor->samples) {error_.clear();return true;}
            publication_started=true;
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
                if (videoTarget) return replace_video_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                                                   std::move(prepared->nativeColor));
#endif
                return replace_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                            std::move(prepared->nativeColor));
            },{DocumentChangeKind::pixels,selected_,{},frame});
        }
        if (bitmap && bitmap->nativeColor) {
            if (!draft_.colorEncoding || original.pixels.size()>=history_budget_)
                return fail("The native filter has no color encoding or working budget");
            std::vector<std::uint8_t> coverage(original.pixels.size());
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x)
                coverage[y*width+x]=std::uint8_t(coverage_at(x,y));
            auto prepared=filter_native_raster(*draft_.colorEncoding,*bitmap,coverage,operation,clouds,
                                               defringe_width,equalize_target,alpha_locked,history_budget_-coverage.size());
            if (!prepared || !prepared->nativeColor)
                return fail(prepared ? "The native filter returned no channels" : prepared.error());
            if (prepared->nativeColor->alpha==bitmap->nativeColor->alpha &&
                prepared->nativeColor->samples==bitmap->nativeColor->samples) {error_.clear();return true;}
            publication_started=true;
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
                if (videoTarget) return replace_video_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                                                   std::move(prepared->nativeColor));
#endif
                return replace_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                            std::move(prepared->nativeColor));
            },{DocumentChangeKind::pixels,selected_,{},frame});
        }
#endif
        auto output = original;
        if (equalize_target) {
            auto input=iiGraphicAdjust::fromArgb32(width,height,original.pixels);
            if (!input) return fail(std::string(input.error().message));
            iiGraphicAdjust::Mask samples{width,height,std::vector<float>(width*height)};
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x)
                samples.coverage[y*width+x]=float(coverage_at(x,y))/255.0F;
            const iiGraphicAdjust::objects::EqualizeSelectionPass pass;
            auto filtered=pass.execute(input->view(),samples.view());
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted=iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
                const auto i=y*width+x;
                const auto coverage=*equalize_target==EqualizeTarget::entire_layer ? 255U : coverage_at(x,y);
                output.pixels[i]=blend_filter_pixel(original.pixels[i],(*converted)[i],coverage,true);
            }
        } else if (defringe_width) {
            // Defringe uses connected components over the whole frame; a
            // per-tile invocation could choose a different interior donor at
            // tile boundaries. Selection coverage is applied only afterwards.
            auto input=iiGraphicAdjust::fromArgb32(width,height,original.pixels);
            if (!input) return fail(std::string(input.error().message));
            const iiGraphicAdjust::objects::DefringePass pass{*defringe_width,defringe_maximum_pixels};
            auto filtered=pass.execute(input->view());
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted=iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
                const auto i=y*width+x;
                output.pixels[i]=blend_filter_pixel(original.pixels[i],(*converted)[i],coverage_at(x,y),true);
            }
        } else if (clouds) {
            const auto rgba = [](std::uint32_t value) -> iiGraphicAdjust::Rgba {
                constexpr float scale = 1.0F / 255.0F;
                return {float((value >> 16) & 255U) * scale, float((value >> 8) & 255U) * scale,
                        float(value & 255U) * scale, float(value >> 24) * scale};
            };
            const iiGraphicAdjust::CloudsOptions options{rgba(clouds->foreground_argb),
                                                         rgba(clouds->background_argb), clouds->seed};
            auto input = iiGraphicAdjust::fromArgb32(width, height, original.pixels);
            if (!input) return fail(std::string(input.error().message));
            auto filtered = clouds->kind == CloudRenderKind::clouds
                ? iiGraphicAdjust::clouds(input->view(), options)
                : iiGraphicAdjust::differenceClouds(input->view(), options);
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted = iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                const auto i = y * width + x;
                output.pixels[i] = blend_filter_pixel(original.pixels[i], (*converted)[i],
                                                       coverage_at(x, y), alpha_locked);
            }
        } else if (operation == ImmediateRasterFilter::average) {
            // Average is global rather than neighborhood-local. Accumulate
            // selected premultiplied color without materializing another frame.
            std::array<long double, 3> sums{};
            long double mass = 0;
            for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                const auto pixel = original.pixels[y * width + x];
                const auto weight = (pixel >> 24) * coverage_at(x, y);
                mass += weight;
                for (unsigned c = 0; c < 3; ++c) sums[c] += ((pixel >> (16U - 8U * c)) & 255U) * weight;
            }
            if (mass > 0) {
                const auto red = std::uint32_t(std::lround(sums[0] / mass));
                const auto green = std::uint32_t(std::lround(sums[1] / mass));
                const auto blue = std::uint32_t(std::lround(sums[2] / mass));
                const auto color = (red << 16) | (green << 8) | blue;
                for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                    const auto i = y * width + x;
                    const auto before = original.pixels[i];
                    output.pixels[i] = blend_filter_pixel(before, (before & 0xff000000U) | color,
                                                           coverage_at(x, y), true);
                }
            }
        } else {
            // The SDK's fixed immediate recipes have support no larger than
            // five pixels (Blur More's Gaussian radius). Each detached tile
            // includes that halo, and only its core is published. Seam tests
            // compare every recipe against an unpartitioned SDK calculation.
            constexpr std::size_t tile_edge = 512, halo = 5;
            for (std::size_t y0 = 0; y0 < height; y0 += tile_edge) {
                const auto y1 = std::min(height, y0 + tile_edge);
                for (std::size_t x0 = 0; x0 < width; x0 += tile_edge) {
                    const auto x1 = std::min(width, x0 + tile_edge);
                    bool selected_tile = !selection_;
                    for (auto y = y0; selection_ && !selected_tile && y < y1; ++y)
                        for (auto x = x0; !selected_tile && x < x1; ++x)
                            selected_tile = coverage_at(x, y) != 0;
                    if (!selected_tile) continue;
                    const auto left = x0 > halo ? x0 - halo : 0;
                    const auto top = y0 > halo ? y0 - halo : 0;
                    const auto right = std::min(width, x1 + halo);
                    const auto bottom = std::min(height, y1 + halo);
                    const auto tile_width = right - left, tile_height = bottom - top;
                    std::vector<std::uint32_t> tile(tile_width * tile_height);
                    for (std::size_t y = top; y < bottom; ++y)
                        std::copy_n(original.pixels.begin() + y * width + left, tile_width,
                                    tile.begin() + (y - top) * tile_width);
                    auto input = iiGraphicAdjust::fromArgb32(tile_width, tile_height, tile);
                    if (!input) return fail(std::string(input.error().message));
                    auto adjusted = evaluate_filter(operation, input->view());
                    if (!adjusted) return fail(std::string(adjusted.error().message));
                    auto converted = iiGraphicAdjust::toArgb32(adjusted->view());
                    if (!converted) return fail(std::string(converted.error().message));
                    for (auto y = y0; y < y1; ++y) for (auto x = x0; x < x1; ++x) {
                        const auto i = y * width + x, local = (y - top) * tile_width + x - left;
                        output.pixels[i] = blend_filter_pixel(original.pixels[i], (*converted)[local],
                                                               coverage_at(x, y), alpha_locked);
                    }
                }
            }
        }
        if (output.pixels == original.pixels) { error_.clear(); return true; }
        publication_started = true;
        return edit([&](DocumentEditor& editor) {
            std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
            if (videoTarget) return replace_video_frame_bitmap(editor,frame,std::move(output),replacement);
#endif
            return replace_frame_bitmap(editor, frame, std::move(output), replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, frame});
    } catch (const std::bad_alloc&) {
        if (publication_started) {
            restore_draft();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        }
        return fail("Insufficient memory for the filter");
    } catch (const std::exception& exception) {
        if (publication_started) { restore_draft(); bind(); }
        return fail(exception.what());
    }
}
} // namespace congregation::native

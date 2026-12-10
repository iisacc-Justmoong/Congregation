#include "ColorModeConversion.h"
#include <iiColorManager/NativeLayerConversion.h>
#include <Validation/Validation.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
using CM=iiColorManager::DocumentColorMode;
using CD=iiColorManager::NativeSampleDepth;

std::optional<CM> color_mode(DocumentColorModel value) noexcept {
    switch (value) {
    case DocumentColorModel::Gray:return CM::Gray;
    case DocumentColorModel::Rgb:return CM::Rgb;
    case DocumentColorModel::Cmyk:return CM::Cmyk;
    case DocumentColorModel::Lab:return CM::Lab;
    }
    return std::nullopt;
}
std::optional<CD> color_depth(DocumentSampleDepth value) noexcept {
    switch (value) {
    case DocumentSampleDepth::U8:return CD::U8;
    case DocumentSampleDepth::U16:return CD::U16;
    case DocumentSampleDepth::F32:return CD::F32;
    }
    return std::nullopt;
}
std::optional<iiColorManager::RenderingIntent> color_intent(DocumentRenderingIntent value) noexcept {
    using I=iiColorManager::RenderingIntent;
    switch (value) {
    case DocumentRenderingIntent::Perceptual:return I::Perceptual;
    case DocumentRenderingIntent::Relative:return I::RelativeColorimetric;
    case DocumentRenderingIntent::Saturation:return I::Saturation;
    case DocumentRenderingIntent::Absolute:return I::AbsoluteColorimetric;
    }
    return std::nullopt;
}
bool add(std::size_t& total,std::size_t amount,std::size_t limit) noexcept {
    if (total>limit || amount>limit-total) return false;
    total+=amount;return true;
}
bool multiply(std::size_t a,std::size_t b,std::size_t& result) noexcept {
    if (b && a>std::numeric_limits<std::size_t>::max()/b) return false;
    result=a*b;return true;
}
bool profile_matches(const iiColorManager::ProfileData& profile,CM mode) {
    const auto parsed=iiColorManager::IccProfileParser{}.execute(profile);
    if (!parsed) return false;
    switch (mode) {
    case CM::Gray:return parsed->colorSpace=="GRAY" && parsed->channels==1;
    case CM::Rgb:return parsed->colorSpace=="RGB " && parsed->channels==3;
    case CM::Cmyk:return parsed->colorSpace=="CMYK" && parsed->channels==4;
    case CM::Lab:return parsed->colorSpace=="Lab " && parsed->channels==3;
    default:return false;
    }
}
bool art_reference(AssetReferenceKind kind) noexcept {
    return kind==AssetReferenceKind::Content || kind==AssetReferenceKind::FillPattern ||
        kind==AssetReferenceKind::VideoFrame || kind==AssetReferenceKind::DynamicVideoOriginal ||
        kind==AssetReferenceKind::DynamicVideoFootage;
}
}

bool color_reference_work_within(const Document& document,std::size_t limit,std::size_t passes) noexcept
{
    if (!limit || !passes) return false;
    std::size_t units=1,lookups=document.layers.size(),nested=0,checks=0;
    if (!add(units,document.layers.size(),limit) || !add(units,document.frames.size(),limit)) return false;
    for (const auto& layer:document.layers) {
        if (layer.valueless_by_exception()) return false;
        if (!add(units,layerProperties(layer).appearance.maskStack.size(),limit)) return false;
        if (const auto* dynamic=std::get_if<DynamicBitmapLayer>(&layer)) {
            if (!add(units,dynamic->originalFrames.size(),limit) ||
                (dynamic->sourceFootage && !add(units,dynamic->sourceFootage->frames.size(),limit))) return false;
        }
        if (const auto* video=std::get_if<VideoLayer>(&layer))
            if (!add(units,video->playback.editedFrames.size(),limit)) return false;
    }
    for (const auto& frame:document.frames)
        if (!add(units,frame.keyframes.size(),limit) || !add(lookups,frame.keyframes.size(),limit)) return false;
    if (!multiply(lookups,document.assets.size(),nested) || !add(units,nested,limit) ||
        !multiply(document.assets.size(),units,checks) || !multiply(checks,passes,checks)) return false;
    return checks<=limit;
}

std::expected<ColorModeConversionPlan,std::string>
prepare_color_mode_conversion(const Document& document,DocumentColorEncoding target,ColorModeConversionLimits limits,
                              const DocumentColorProfile& legacySrgb)
{
    try {
        const auto mode=color_mode(target.model);
        const auto depth=color_depth(target.depth);
        const auto intent=color_intent(target.intent);
        if (!mode || !depth || !intent || !limits.maximumAssets || !limits.maximumPixels ||
            !limits.maximumBytes || !limits.maximumReferenceChecks || !validate(document).ok() ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb))
            return std::unexpected("Invalid document, color mode or conversion limits");
        if (document.colorEncoding && document.colorEncoding->depth==DocumentSampleDepth::F32 &&
            target.depth!=DocumentSampleDepth::F32)
            return std::unexpected("Reducing 32-bit HDR requires the deferred HDR toning interface");
        if (!color_reference_work_within(document,limits.maximumReferenceChecks,1))
            return std::unexpected("Color conversion exceeds its reference-work budget");
        for (const auto& layer:document.layers) if (layerRole(layer)==LayerRole::Artwork) {
            if (!std::holds_alternative<StaticBitmapLayer>(layer) && !std::holds_alternative<DynamicBitmapLayer>(layer))
                return std::unexpected("This artwork contains a visual source that needs color-aware conversion");
            const auto& appearance=layerProperties(layer).appearance;
            if (!appearance.styles.effects.empty() || !appearance.filters.empty())
                return std::unexpected("Color conversion of editable layer effects is not yet available");
        }
        for (const auto& group:document.relations.groups.groups())
            if (!group.appearance.styles.effects.empty())
                return std::unexpected("Color conversion of editable group effects is not yet available");

        iiColorManager::ProfileData destination{target.working.id,target.working.bytes};
        iiColorManager::ProfileData preview{target.preview.id,target.preview.bytes};
        if (!profile_matches(destination,*mode) || !profile_matches(preview,CM::Rgb))
            return std::unexpected("The supplied working or preview ICC profile is incompatible");
        if (document.colorEncoding && document.colorEncoding->preview!=target.preview)
            return std::unexpected("The document preview profile cannot change during mode conversion");
        iiColorManager::ProfileData source=document.colorEncoding
            ? iiColorManager::ProfileData{document.colorEncoding->working.id,document.colorEncoding->working.bytes}
            : preview;
        const auto oldMode=document.colorEncoding ? color_mode(document.colorEncoding->model) : std::optional{CM::Rgb};
        const auto oldDepth=document.colorEncoding ? color_depth(document.colorEncoding->depth) : std::optional{CD::U8};
        if (!oldMode || !oldDepth || !profile_matches(source,*oldMode))
            return std::unexpected("The document working ICC profile is incompatible");

        ColorModeConversionPlan plan{document.authorship.revision(),std::move(target),{}};
        std::size_t retained=0,totalPixels=0;
        for (const auto* profile:{&plan.encoding->working,&plan.encoding->preview})
            if (!add(retained,profile->id.size(),limits.maximumBytes) || !add(retained,profile->bytes.size(),limits.maximumBytes))
                return std::unexpected("Color profiles exceed the memory budget");
        for (const auto* profile:{&source,&destination,&preview})
            if (!add(retained,profile->id.size(),limits.maximumBytes) || !add(retained,profile->bytes.size(),limits.maximumBytes))
                return std::unexpected("Color profiles exceed the memory budget");
        for (const auto& asset:document.assets) {
            bool visual=false,protectedUse=false;
            for (const auto& ref:assetReferences(document,assetId(asset))) {
                const bool artwork=ref.layerIndex<document.layers.size() && layerRole(document.layers[ref.layerIndex])==LayerRole::Artwork;
                if (artwork && art_reference(ref.kind)) visual=true;
                else protectedUse=true;
            }
            const auto* raster=std::get_if<RasterAsset>(&asset);
            if (raster && raster->nativeColor) visual=true; // Includes detached native assets.
            if (!visual) continue;
            if (!raster || raster->scene3D || protectedUse)
                return std::unexpected("A color source is shared with a mask or cannot retain native channels");
            if (plan.rasters.size()>=limits.maximumAssets || raster->pixels.width<=0 || raster->pixels.height<=0)
                return std::unexpected("Color conversion exceeds its asset budget");
            const auto count=raster->pixels.pixels.size();
            if (!add(totalPixels,count,limits.maximumPixels))
                return std::unexpected("Color conversion exceeds its pixel budget");
            iiColorManager::NativeColorSamples input;
            input.width=std::uint32_t(raster->pixels.width);input.height=std::uint32_t(raster->pixels.height);
            const bool native=bool(raster->nativeColor);
            input.mode=native ? *oldMode : CM::Rgb; input.depth=native ? *oldDepth : CD::U8;
            input.alpha=native ? raster->nativeColor->alpha : true;
            if (native) {
                if (raster->nativeColor->samples.size()>limits.maximumBytes-retained)
                    return std::unexpected("Color conversion exceeds its memory budget");
                input.bytes=raster->nativeColor->samples;
            }
            else {
                std::size_t size=0;
                if (!multiply(count,4,size) || size>limits.maximumBytes-retained)
                    return std::unexpected("Color conversion exceeds its memory budget");
                input.bytes.reserve(size);
                for (const auto argb:raster->pixels.pixels) {
                    input.bytes.push_back(std::uint8_t(argb>>16));input.bytes.push_back(std::uint8_t(argb>>8));
                    input.bytes.push_back(std::uint8_t(argb));input.bytes.push_back(std::uint8_t(argb>>24));
                }
            }
            if (input.bytes.size()>limits.maximumBytes-retained)
                return std::unexpected("Color conversion exceeds its memory budget");
            iiColorManager::NativeColorLayer layer{raster->id,std::move(input)};
            const auto& actualSource=native ? source : preview;
            auto converted=iiColorManager::convertNativeLayers({std::span{&layer,1},layer.samples.mode,layer.samples.depth,
                *mode,*depth,&actualSource,&destination,*intent,plan.encoding->blackPointCompensation,
                1,count,limits.maximumBytes-retained-layer.samples.bytes.size()});
            if (!converted) return std::unexpected(converted.error().message);
            auto output=std::move(converted->front());
            std::vector<std::uint8_t>{}.swap(layer.samples.bytes);
            std::size_t previewStorage=0;
            if (!multiply(count,8,previewStorage) || output.samples.bytes.size()>limits.maximumBytes-retained ||
                previewStorage>limits.maximumBytes-retained-output.samples.bytes.size())
                return std::unexpected("Color preview exceeds its memory budget");
            auto displayed=iiColorManager::convertNativeLayers({std::span{&output,1},*mode,*depth,CM::Rgb,CD::U8,
                &destination,&preview,*intent,plan.encoding->blackPointCompensation,1,count,
                limits.maximumBytes-retained-output.samples.bytes.size()-previewStorage,true});
            if (!displayed) return std::unexpected(displayed.error().message);
            const auto& bytes=displayed->front().samples.bytes;
            const auto stride=output.samples.alpha ? 4U : 3U;
            if (count>std::numeric_limits<std::size_t>::max()/stride || bytes.size()!=count*stride)
                return std::unexpected("Invalid color preview returned by the color manager");
            RasterAsset replacement;replacement.id=raster->id;replacement.textSource=raster->textSource;
            replacement.pixels.width=raster->pixels.width;replacement.pixels.height=raster->pixels.height;
            replacement.pixels.pixels.reserve(count);
            for (std::size_t i=0;i<count;++i) {
                const auto at=i*stride;
                const unsigned alpha=output.samples.alpha ? bytes[at+3] : 255U;
                replacement.pixels.pixels.push_back((std::uint32_t(alpha)<<24)|(std::uint32_t(bytes[at])<<16)|
                    (std::uint32_t(bytes[at+1])<<8)|bytes[at+2]);
            }
            NativeRasterColor color{output.samples.alpha,std::move(output.samples.bytes),replacement.pixels.pixels};
            if (!add(retained,color.samples.size(),limits.maximumBytes) || !add(retained,previewStorage,limits.maximumBytes) ||
                !add(retained,replacement.id.size(),limits.maximumBytes))
                return std::unexpected("Color conversion exceeds its result budget");
            replacement.nativeColor=std::make_shared<const NativeRasterColor>(std::move(color));
            plan.rasters.push_back(std::move(replacement));
        }
        // The existing legacy representation is exactly sRGB RGB8. Returning
        // to that representation restores ordinary raster editing without
        // retaining duplicate native buffers for identical channel values.
        if (plan.encoding->model==DocumentColorModel::Rgb && plan.encoding->depth==DocumentSampleDepth::U8 &&
            plan.encoding->working==legacySrgb && plan.encoding->preview==legacySrgb) {
            for (auto& raster:plan.rasters) raster.nativeColor.reset();
            plan.encoding.reset();
        }
        return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for color conversion");}
      catch (const std::exception& e) {return std::unexpected(std::string("Color conversion failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_color_source(const DocumentColorEncoding& encoding,std::string id,::RasterLayer pixels,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || id.empty() || !maximumBytes || pixels.width<=0 || pixels.height<=0 ||
            std::uint64_t(pixels.width)*pixels.height!=pixels.pixels.size() ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb))
            return std::unexpected("Invalid native color source");
        const auto count=pixels.pixels.size();std::size_t rgbaBytes=0,fixed=0;
        if (!multiply(count,4,rgbaBytes) || !add(fixed,rgbaBytes,maximumBytes) ||
            !add(fixed,rgbaBytes,maximumBytes)) return std::unexpected("The color source exceeds its memory budget");
        iiColorManager::ProfileData source{encoding.preview.id,encoding.preview.bytes};
        iiColorManager::ProfileData destination{encoding.working.id,encoding.working.bytes};
        for (const auto* p:{&source,&destination})
            if (!add(fixed,p->bytes.size(),maximumBytes) || !add(fixed,p->id.size(),maximumBytes))
                return std::unexpected("Color profiles exceed the memory budget");
        if (!profile_matches(source,CM::Rgb) || !profile_matches(destination,*mode))
            return std::unexpected("The native color source has incompatible ICC profiles");
        iiColorManager::NativeColorLayer input{id,{std::uint32_t(pixels.width),std::uint32_t(pixels.height),CM::Rgb,CD::U8,true,{}}};
        input.samples.bytes.reserve(rgbaBytes);
        for (const auto value:pixels.pixels) {
            input.samples.bytes.push_back(std::uint8_t(value>>16));input.samples.bytes.push_back(std::uint8_t(value>>8));
            input.samples.bytes.push_back(std::uint8_t(value));input.samples.bytes.push_back(std::uint8_t(value>>24));
        }
        auto converted=iiColorManager::convertNativeLayers({std::span{&input,1},CM::Rgb,CD::U8,*mode,*depth,&source,&destination,
            *intent,encoding.blackPointCompensation,1,count,maximumBytes-fixed});
        if (!converted) return std::unexpected(converted.error().message);
        auto native=std::move(converted->front());std::vector<std::uint8_t>{}.swap(input.samples.bytes);
        fixed-=rgbaBytes;
        if (!add(fixed,native.samples.bytes.size(),maximumBytes) || !add(fixed,rgbaBytes,maximumBytes))
            return std::unexpected("The color source exceeds its memory budget");
        auto display=iiColorManager::convertNativeLayers({std::span{&native,1},*mode,*depth,CM::Rgb,CD::U8,
            &destination,&source,*intent,encoding.blackPointCompensation,1,count,maximumBytes-fixed,true});
        if (!display) return std::unexpected(display.error().message);
        const auto& rgba=display->front().samples.bytes;
        if (rgba.size()!=rgbaBytes) return std::unexpected("The color manager returned an invalid preview");
        for (std::size_t i=0;i<count;++i)
            pixels.pixels[i]=(std::uint32_t(rgba[4*i+3])<<24)|(std::uint32_t(rgba[4*i])<<16)|
                (std::uint32_t(rgba[4*i+1])<<8)|rgba[4*i+2];
        RasterAsset result;result.id=std::move(id);result.pixels=std::move(pixels);
        NativeRasterColor color{true,std::move(native.samples.bytes),result.pixels.pixels};
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(color));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for a native color source");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native color source failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_preview_edit(const DocumentColorEncoding& encoding,const RasterAsset& original,
                            std::string replacementId,::RasterLayer edited,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);
        const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || !maximumBytes || replacementId.empty() || !original.nativeColor ||
            original.scene3D || edited.width!=original.pixels.width || edited.height!=original.pixels.height ||
            edited.pixels.size()!=original.pixels.pixels.size() || original.nativeColor->preview!=original.pixels.pixels)
            return std::unexpected("The native color edit source is invalid or stale");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto count=edited.pixels.size();
        const auto colorBytes=std::size_t(channels)*width;
        const auto oldStride=colorBytes+(original.nativeColor->alpha ? width : 0U);
        std::size_t oldBytes=0;
        if (!multiply(count,oldStride,oldBytes) || oldBytes!=original.nativeColor->samples.size())
            return std::unexpected("The native color source has invalid channel storage");
        bool alpha=original.nativeColor->alpha;
        if (!alpha) for (std::size_t i=0;i<count;++i) {
            if ((original.pixels.pixels[i]>>24)!=255U)
                return std::unexpected("The native color source has inconsistent opaque alpha");
            alpha=alpha || (edited.pixels[i]>>24)!=255U;
        }
        const auto stride=colorBytes+(alpha ? width : 0U);
        std::size_t samples=0,previewBytes=0,fixed=0;
        if (!multiply(count,stride,samples) || !multiply(count,8,previewBytes) ||
            !add(fixed,samples,maximumBytes) || !add(fixed,previewBytes,maximumBytes))
            return std::unexpected("The native color edit exceeds its memory budget");
        iiColorManager::ProfileData source{encoding.preview.id,encoding.preview.bytes};
        iiColorManager::ProfileData destination{encoding.working.id,encoding.working.bytes};
        for (const auto* p:{&source,&destination})
            if (!add(fixed,p->id.size(),maximumBytes) || !add(fixed,p->bytes.size(),maximumBytes))
                return std::unexpected("The native color profiles exceed the memory budget");
        if (!profile_matches(source,CM::Rgb) || !profile_matches(destination,*mode))
            return std::unexpected("The native color edit has incompatible ICC profiles");
        std::vector<std::uint8_t> values(samples);
        const auto writeAlpha=[&](std::uint8_t* out,unsigned value) {
            if (width==1) {out[0]=std::uint8_t(value);return;}
            std::uint32_t bits=width==2 ? value*257U : std::bit_cast<std::uint32_t>(float(value)/255.0F);
            for (unsigned i=0;i<width;++i) out[i]=std::uint8_t(bits>>(8*i));
        };
        for (std::size_t i=0;i<count;++i) {
            const auto* old=original.nativeColor->samples.data()+i*oldStride;
            auto* next=values.data()+i*stride;
            std::copy_n(old,colorBytes,next);
            if (alpha) {
                if (original.nativeColor->alpha) std::copy_n(old+colorBytes,width,next+colorBytes);
                else writeAlpha(next+colorBytes,255);
                if ((original.pixels.pixels[i]>>24)!=(edited.pixels[i]>>24))
                    writeAlpha(next+colorBytes,edited.pixels[i]>>24);
            }
        }

        // Small stripes bound ICC temporaries independently of document size.
        // Only pixels whose displayed RGB changed undergo a round trip; this
        // preserves all precision and hidden colors outside the edited area.
        constexpr std::size_t stripeLimit=8192;
        std::vector<std::size_t> indices;indices.reserve(std::min(count,stripeLimit));
        iiColorManager::NativeColorLayer stripe{"edit",{0,1,CM::Rgb,CD::U8,false,{}}};
        stripe.samples.bytes.reserve(std::min(count,stripeLimit)*3);
        const auto flush=[&]() -> std::expected<void,std::string> {
            if (indices.empty()) return {};
            stripe.samples.width=std::uint32_t(indices.size());
            std::size_t temporary=0;
            if (!multiply(indices.capacity(),sizeof(std::size_t),temporary) ||
                !add(temporary,stripe.samples.bytes.capacity(),maximumBytes) ||
                temporary>maximumBytes-fixed)
                return std::unexpected("The native color edit exceeds its working budget");
            auto converted=iiColorManager::convertNativeLayers({std::span{&stripe,1},CM::Rgb,CD::U8,*mode,*depth,
                &source,&destination,*intent,encoding.blackPointCompensation,1,indices.size(),maximumBytes-fixed-temporary});
            if (!converted) return std::unexpected(converted.error().message);
            auto native=std::move(converted->front());
            if (native.samples.bytes.size()!=indices.size()*colorBytes || native.samples.bytes.size()>maximumBytes-fixed-temporary)
                return std::unexpected("The color manager returned invalid native samples");
            auto preview=iiColorManager::convertNativeLayers({std::span{&native,1},*mode,*depth,CM::Rgb,CD::U8,
                &destination,&source,*intent,encoding.blackPointCompensation,1,indices.size(),
                maximumBytes-fixed-temporary-native.samples.bytes.size(),true});
            if (!preview) return std::unexpected(preview.error().message);
            const auto& rgb=preview->front().samples.bytes;
            if (rgb.size()!=indices.size()*3) return std::unexpected("The color manager returned an invalid preview");
            for (std::size_t i=0;i<indices.size();++i) {
                const auto index=indices[i];
                std::copy_n(native.samples.bytes.data()+i*colorBytes,colorBytes,values.data()+index*stride);
                edited.pixels[index]=(edited.pixels[index]&0xff000000U)|(std::uint32_t(rgb[i*3])<<16)|
                    (std::uint32_t(rgb[i*3+1])<<8)|rgb[i*3+2];
            }
            indices.clear();stripe.samples.bytes.clear();return {};
        };
        for (std::size_t i=0;i<count;++i) {
            if ((original.pixels.pixels[i]&0x00ffffffU)==(edited.pixels[i]&0x00ffffffU)) continue;
            indices.push_back(i);const auto pixel=edited.pixels[i];
            stripe.samples.bytes.push_back(std::uint8_t(pixel>>16));
            stripe.samples.bytes.push_back(std::uint8_t(pixel>>8));
            stripe.samples.bytes.push_back(std::uint8_t(pixel));
            if (indices.size()==stripeLimit) if (auto result=flush();!result) return std::unexpected(result.error());
        }
        if (auto result=flush();!result) return std::unexpected(result.error());
        RasterAsset replacement;replacement.id=std::move(replacementId);replacement.pixels=std::move(edited);
        NativeRasterColor color{alpha,std::move(values),replacement.pixels.pixels};
        replacement.nativeColor=std::make_shared<const NativeRasterColor>(std::move(color));
        return replacement;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for the native color edit");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native color edit failed: ")+e.what());}
}
std::expected<RasterAsset,std::string>
prepare_native_invert(const DocumentColorEncoding& encoding,const RasterAsset& original,
                      std::string replacementId,std::span<const std::uint8_t> coverage,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || !maximumBytes || replacementId.empty() || !original.nativeColor || original.scene3D ||
            original.pixels.width<=0 || original.pixels.height<=0 ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb) ||
            original.nativeColor->preview!=original.pixels.pixels)
            return std::unexpected("The native inversion source is invalid or stale");
        std::size_t count=0;
        if (!multiply(std::size_t(original.pixels.width),std::size_t(original.pixels.height),count) ||
            count!=original.pixels.pixels.size() || coverage.size()!=count)
            return std::unexpected("The native inversion extent is invalid");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto colorBytes=std::size_t(channels)*width;
        const auto stride=colorBytes+(original.nativeColor->alpha ? width : 0U);
        std::size_t sampleBytes=0,previewBytes=0,fixed=0;
        if (!multiply(count,stride,sampleBytes) || sampleBytes!=original.nativeColor->samples.size() ||
            !multiply(count,2*sizeof(std::uint32_t),previewBytes) || !add(fixed,sampleBytes,maximumBytes) ||
            !add(fixed,previewBytes,maximumBytes))
            return std::unexpected("The native inversion exceeds its memory budget");
        iiColorManager::ProfileData source{encoding.working.id,encoding.working.bytes};
        iiColorManager::ProfileData destination{encoding.preview.id,encoding.preview.bytes};
        for (const auto* profile:{&source,&destination})
            if (!add(fixed,profile->id.size(),maximumBytes) || !add(fixed,profile->bytes.size(),maximumBytes))
                return std::unexpected("The native inversion profiles exceed the memory budget");
        if (!profile_matches(source,*mode) || !profile_matches(destination,CM::Rgb))
            return std::unexpected("The native inversion has incompatible ICC profiles");
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        NativeRasterColor native;native.alpha=original.nativeColor->alpha;native.samples=original.nativeColor->samples;
        static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
        const auto read=[&](const std::uint8_t* in) {
            std::uint32_t value=0;for (unsigned i=0;i<width;++i) value|=std::uint32_t(in[i])<<(8*i);return value;
        };
        const auto write=[&](std::uint8_t* out,std::uint32_t bits) {
            for (unsigned i=0;i<width;++i) out[i]=std::uint8_t(bits>>(8*i));
        };
        constexpr std::size_t stripeLimit=8192;
        std::vector<std::size_t> indices;indices.reserve(std::min(count,stripeLimit));
        iiColorManager::NativeColorLayer stripe{"invert",{0,1,*mode,*depth,false,{}}};
        stripe.samples.bytes.reserve(std::min(count,stripeLimit)*colorBytes);
        const auto flush=[&]() -> std::expected<void,std::string> {
            if (indices.empty()) return {};
            stripe.samples.width=std::uint32_t(indices.size());
            std::size_t temporary=0;
            if (!multiply(indices.capacity(),sizeof(std::size_t),temporary) ||
                !add(temporary,stripe.samples.bytes.capacity(),maximumBytes) || temporary>maximumBytes-fixed)
                return std::unexpected("The native inversion exceeds its working budget");
            auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},*mode,*depth,CM::Rgb,CD::U8,
                &source,&destination,*intent,encoding.blackPointCompensation,1,indices.size(),maximumBytes-fixed-temporary,true});
            if (!displayed) return std::unexpected(displayed.error().message);
            const auto& rgb=displayed->front().samples.bytes;
            if (rgb.size()!=indices.size()*3) return std::unexpected("The color manager returned an invalid inversion preview");
            for (std::size_t i=0;i<indices.size();++i) {
                auto& pixel=result.pixels.pixels[indices[i]];
                pixel=(pixel&0xff000000U)|(std::uint32_t(rgb[i*3])<<16)|(std::uint32_t(rgb[i*3+1])<<8)|rgb[i*3+2];
            }
            indices.clear();stripe.samples.bytes.clear();return {};
        };
        for (std::size_t i=0;i<count;++i) {
            auto* sample=native.samples.data()+i*stride;
            double alpha=1;
            if (native.alpha) {
                const auto bits=read(sample+colorBytes);
                alpha=width==1 ? double(bits)/255. : width==2 ? double(bits)/65535. : double(std::bit_cast<float>(bits));
                if (!std::isfinite(alpha) || alpha<0 || alpha>1)
                    return std::unexpected("The native inversion source has invalid alpha");
            }
            bool changed=false;
            for (unsigned channel=0;channel<channels;++channel) {
                auto* component=sample+std::size_t(channel)*width;
                const auto before=read(component);auto after=before;
                if (width==4) {
                    const auto value=std::bit_cast<float>(before);
                    if (!std::isfinite(value)) return std::unexpected("The native inversion source has a nonfinite channel");
                    if (coverage[i] && alpha>0) {
                        const auto output=double(value)+(1.-2.*double(value))*(double(coverage[i])/255.);
                        if (!std::isfinite(output) || std::abs(output)>std::numeric_limits<float>::max())
                            return std::unexpected("The inverted HDR channel exceeds its numeric range");
                        after=std::bit_cast<std::uint32_t>(static_cast<float>(output));
                    }
                } else if (coverage[i] && alpha>0) {
                    const unsigned maximum=width==1 ? 255U : 65535U;
                    after=(before*(255U-coverage[i])+(maximum-before)*coverage[i]+127U)/255U;
                }
                if (after!=before) {write(component,after);changed=true;}
            }
            if (!changed) continue;
            indices.push_back(i);
            stripe.samples.bytes.insert(stripe.samples.bytes.end(),sample,sample+colorBytes);
            if (indices.size()==stripeLimit) if (auto status=flush();!status) return std::unexpected(status.error());
        }
        if (auto status=flush();!status) return std::unexpected(status.error());
        native.preview=result.pixels.pixels;
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native inversion");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native inversion failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_desaturate(const DocumentColorEncoding& encoding,const RasterAsset& original,
                          std::string replacementId,std::span<const std::uint8_t> coverage,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || !maximumBytes || replacementId.empty() || !original.nativeColor ||
            original.scene3D || original.pixels.width<=0 || original.pixels.height<=0 ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb) ||
            original.nativeColor->preview!=original.pixels.pixels)
            return std::unexpected("The native desaturation source is invalid or stale");
        std::size_t count=0;
        if (!multiply(std::size_t(original.pixels.width),std::size_t(original.pixels.height),count) ||
            count!=original.pixels.pixels.size() || coverage.size()!=count)
            return std::unexpected("The native desaturation extent is invalid");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto colorBytes=std::size_t(channels)*width;
        const auto stride=colorBytes+(original.nativeColor->alpha ? width : 0U);
        std::size_t sampleBytes=0,previewBytes=0,fixed=0;
        if (!multiply(count,stride,sampleBytes) || sampleBytes!=original.nativeColor->samples.size() ||
            !multiply(count,2*sizeof(std::uint32_t),previewBytes) || !add(fixed,sampleBytes,maximumBytes) ||
            !add(fixed,previewBytes,maximumBytes))
            return std::unexpected("The native desaturation exceeds its memory budget");
        iiColorManager::ProfileData source{encoding.working.id,encoding.working.bytes};
        iiColorManager::ProfileData destination{encoding.preview.id,encoding.preview.bytes};
        std::size_t profileBytes=0;
        for (const auto* profile:{&source,&destination})
            if (!add(profileBytes,profile->id.size(),maximumBytes) || !add(profileBytes,profile->bytes.size(),maximumBytes))
                return std::unexpected("The native desaturation profiles exceed the memory budget");
        if (!add(fixed,profileBytes,maximumBytes) || !profile_matches(source,*mode) || !profile_matches(destination,CM::Rgb))
            return std::unexpected("The native desaturation profiles are incompatible or exceed the memory budget");

        // Each stripe bounds the RGB conversion and ICC scratch independently
        // of the frame size. Profile copies are explicitly reserved because
        // the color-manager request values own their profile bytes.
        std::size_t profileScratch=0;
        if (!multiply(profileBytes,4,profileScratch) || profileScratch>=maximumBytes-fixed)
            return std::unexpected("The native desaturation has no working memory budget");
        const auto available=maximumBytes-fixed;
        const auto stripeLimit=std::min<std::size_t>({count,2048,(available-profileScratch)/256});
        if (!stripeLimit) return std::unexpected("The native desaturation has no stripe memory budget");
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        NativeRasterColor native;native.alpha=original.nativeColor->alpha;native.samples=original.nativeColor->samples;
        static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
        const auto read=[&](const std::uint8_t* in) {
            std::uint32_t value=0;for (unsigned i=0;i<width;++i) value|=std::uint32_t(in[i])<<(8*i);return value;
        };
        const auto write=[&](std::uint8_t* out,std::uint32_t bits) {
            for (unsigned i=0;i<width;++i) out[i]=std::uint8_t(bits>>(8*i));
        };
        std::vector<std::size_t> indices;indices.reserve(stripeLimit);
        iiColorManager::NativeColorLayer stripe{"desaturate",{0,1,*mode,*depth,false,{}}};
        stripe.samples.bytes.reserve(stripeLimit*colorBytes);
        const auto flush=[&]() -> std::expected<void,std::string> {
            if (indices.empty()) return {};
            stripe.samples.width=std::uint32_t(indices.size());
            if (*mode==CM::Cmyk || *mode==CM::Lab) {
                // Photoshop defines desaturation in terms of RGB lightness.
                // Transform bounded native samples through the document's
                // explicit RGB profile, then return to its working profile;
                // no 8-bit presentation pixels participate in this edit.
                auto decoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Decode,
                    &stripe.samples,nullptr,*depth,false,indices.size(),available});
                if (!decoded || !decoded->image)
                    return std::unexpected(decoded ? "The color manager returned no native samples" : decoded.error().message);
                auto rgb=iiColorManager::IccColorTransform{}.execute({std::move(*decoded->image),source,destination,
                    CM::Rgb,*intent,encoding.blackPointCompensation});
                if (!rgb || rgb->samples.size()!=indices.size()*3)
                    return std::unexpected(rgb ? "The color manager returned invalid RGB samples" : rgb.error().message);
                std::vector<std::uint8_t> rgbChanged(indices.size());
                for (std::size_t i=0;i<indices.size();++i) {
                    auto* pixel=rgb->samples.data()+i*3;
                    const auto [low,high]=std::minmax({pixel[0],pixel[1],pixel[2]});
                    rgbChanged[i]=std::uint8_t(low!=high);
                    pixel[0]=pixel[1]=pixel[2]=std::midpoint(low,high);
                }
                auto converted=iiColorManager::IccColorTransform{}.execute({std::move(*rgb),destination,source,
                    *mode,*intent,encoding.blackPointCompensation});
                if (!converted) return std::unexpected(converted.error().message);
                auto encoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Encode,
                    nullptr,&*converted,*depth,false,indices.size(),available});
                if (!encoded || !encoded->native || encoded->native->bytes.size()!=indices.size()*colorBytes)
                    return std::unexpected(encoded ? "The color manager returned invalid native samples" : encoded.error().message);
                std::size_t changed=0;
                for (std::size_t i=0;i<indices.size();++i) {
                    if (!rgbChanged[i]) continue;
                    const auto index=indices[i];auto* sample=native.samples.data()+index*stride;
                    bool different=false;
                    for (unsigned channel=0;channel<channels;++channel) {
                        auto* component=sample+std::size_t(channel)*width;
                        const auto before=read(component);
                        const auto after=read(encoded->native->bytes.data()+i*colorBytes+std::size_t(channel)*width);
                        const auto mixed=(before*(255U-coverage[index])+after*coverage[index]+127U)/255U;
                        if (mixed!=before) {write(component,mixed);different=true;}
                    }
                    if (!different) continue;
                    indices[changed]=index;
                    std::copy_n(sample,colorBytes,stripe.samples.bytes.data()+changed*colorBytes);
                    ++changed;
                }
                indices.resize(changed);stripe.samples.bytes.resize(changed*colorBytes);
                stripe.samples.width=std::uint32_t(changed);
            }
            if (!indices.empty()) {
                const auto inputBytes=indices.size()*(sizeof(std::size_t)+colorBytes);
                if (inputBytes>=available) return std::unexpected("The native desaturation exceeds its working budget");
                auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},*mode,*depth,CM::Rgb,CD::U8,
                    &source,&destination,*intent,encoding.blackPointCompensation,1,indices.size(),available-inputBytes,true});
                if (!displayed) return std::unexpected(displayed.error().message);
                const auto& rgb=displayed->front().samples.bytes;
                if (rgb.size()!=indices.size()*3) return std::unexpected("The color manager returned an invalid desaturation preview");
                for (std::size_t i=0;i<indices.size();++i) {
                    auto& pixel=result.pixels.pixels[indices[i]];
                    pixel=(pixel&0xff000000U)|(std::uint32_t(rgb[i*3])<<16)|(std::uint32_t(rgb[i*3+1])<<8)|rgb[i*3+2];
                }
            }
            indices.clear();stripe.samples.bytes.clear();return {};
        };
        for (std::size_t i=0;i<count;++i) {
            auto* sample=native.samples.data()+i*stride;
            double alpha=1;
            if (native.alpha) {
                const auto bits=read(sample+colorBytes);
                alpha=width==1 ? double(bits)/255. : width==2 ? double(bits)/65535. : double(std::bit_cast<float>(bits));
                if (!std::isfinite(alpha) || alpha<0 || alpha>1)
                    return std::unexpected("The native desaturation source has invalid alpha");
            }
            if (*depth==CD::F32) for (unsigned c=0;c<channels;++c)
                if (!std::isfinite(std::bit_cast<float>(read(sample+std::size_t(c)*width))))
                    return std::unexpected("The native desaturation source has a nonfinite channel");
            if (!coverage[i] || alpha==0 || *mode==CM::Gray) continue;
            if (*mode==CM::Rgb) {
                bool changed=false;
                if (width==4) {
                    std::array<double,3> values{};
                    for (unsigned c=0;c<3;++c) values[c]=std::bit_cast<float>(read(sample+std::size_t(c)*width));
                    const auto [low,high]=std::minmax({values[0],values[1],values[2]});
                    const auto gray=std::midpoint(low,high);
                    for (unsigned c=0;c<3;++c) {
                        const auto value=std::lerp(values[c],gray,double(coverage[i])/255.);
                        if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                            return std::unexpected("The desaturated HDR channel exceeds its numeric range");
                        const auto bits=std::bit_cast<std::uint32_t>(static_cast<float>(value));
                        auto* component=sample+std::size_t(c)*width;
                        if (bits!=read(component)) {write(component,bits);changed=true;}
                    }
                } else {
                    std::array<std::uint32_t,3> values{};
                    for (unsigned c=0;c<3;++c) values[c]=read(sample+std::size_t(c)*width);
                    const auto [low,high]=std::minmax({values[0],values[1],values[2]});
                    for (unsigned c=0;c<3;++c) {
                        const auto value=(values[c]*(510U-2U*coverage[i])+(low+high)*coverage[i]+255U)/510U;
                        auto* component=sample+std::size_t(c)*width;
                        if (value!=values[c]) {write(component,value);changed=true;}
                    }
                }
                if (!changed) continue;
            }
            indices.push_back(i);stripe.samples.bytes.insert(stripe.samples.bytes.end(),sample,sample+colorBytes);
            if (indices.size()==stripeLimit) if (auto status=flush();!status) return std::unexpected(status.error());
        }
        if (auto status=flush();!status) return std::unexpected(status.error());
        native.preview=result.pixels.pixels;
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native desaturation");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native desaturation failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_automatic_adjustment(const DocumentColorEncoding& encoding,const RasterAsset& original,
                                    std::string replacementId,std::span<const std::uint8_t> coverage,
                                    NativeAutomaticAdjustment operation,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || !maximumBytes || replacementId.empty() || !original.nativeColor ||
            original.scene3D || original.pixels.width<=0 || original.pixels.height<=0 ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb) ||
            (operation!=NativeAutomaticAdjustment::Tone && operation!=NativeAutomaticAdjustment::Contrast &&
             operation!=NativeAutomaticAdjustment::Color) || original.nativeColor->preview!=original.pixels.pixels)
            return std::unexpected("The native automatic adjustment source is invalid or stale");
        std::size_t count=0;
        if (!multiply(std::size_t(original.pixels.width),std::size_t(original.pixels.height),count) ||
            count!=original.pixels.pixels.size() || coverage.size()!=count)
            return std::unexpected("The native automatic adjustment extent is invalid");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto colorBytes=std::size_t(channels)*width;
        const auto stride=colorBytes+(original.nativeColor->alpha ? width : 0U);
        std::size_t sampleBytes=0,previewBytes=0,fixed=0;
        if (!multiply(count,stride,sampleBytes) || sampleBytes!=original.nativeColor->samples.size() ||
            !multiply(count,2*sizeof(std::uint32_t),previewBytes) || !add(fixed,sampleBytes,maximumBytes) ||
            !add(fixed,previewBytes,maximumBytes))
            return std::unexpected("The native automatic adjustment exceeds its memory budget");
        iiColorManager::ProfileData source{encoding.working.id,encoding.working.bytes};
        iiColorManager::ProfileData destination{encoding.preview.id,encoding.preview.bytes};
        std::size_t profileBytes=0,profileScratch=0;
        for (const auto* profile:{&source,&destination})
            if (!add(profileBytes,profile->id.size(),maximumBytes) || !add(profileBytes,profile->bytes.size(),maximumBytes))
                return std::unexpected("The native automatic adjustment profiles exceed the memory budget");
        if (!multiply(profileBytes,5,profileScratch) || !add(fixed,profileScratch,maximumBytes) ||
            !profile_matches(source,*mode) || !profile_matches(destination,CM::Rgb))
            return std::unexpected("The native automatic adjustment profiles are incompatible or exceed the memory budget");
        static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
        const auto read=[&](const std::uint8_t* in) {
            std::uint32_t value=0;for (unsigned i=0;i<width;++i) value|=std::uint32_t(in[i])<<(8*i);return value;
        };
        const auto write=[&](std::uint8_t* out,std::uint32_t bits) {
            for (unsigned i=0;i<width;++i) out[i]=std::uint8_t(bits>>(8*i));
        };
        const auto visible=[&](const std::uint8_t* sample) {
            if (!original.nativeColor->alpha) return true;
            const auto bits=read(sample+colorBytes);
            return width==4 ? std::bit_cast<float>(bits)>0 : bits!=0;
        };
        std::size_t selected=0;
        for (std::size_t i=0;i<count;++i) {
            const auto* sample=original.nativeColor->samples.data()+i*stride;
            if (original.nativeColor->alpha && width==4) {
                const auto alpha=std::bit_cast<float>(read(sample+colorBytes));
                if (!std::isfinite(alpha) || alpha<0 || alpha>1)
                    return std::unexpected("The native automatic adjustment source has invalid alpha");
            }
            if (*depth==CD::F32) for (unsigned c=0;c<channels;++c)
                if (!std::isfinite(std::bit_cast<float>(read(sample+std::size_t(c)*width))))
                    return std::unexpected("The native automatic adjustment source has a nonfinite channel");
            if (coverage[i] && visible(sample)) ++selected;
        }
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        if (!selected) {result.nativeColor=original.nativeColor;return result;}
        std::size_t histogramBytes=0;
        if (!multiply(selected,3*sizeof(double),histogramBytes) || !add(fixed,histogramBytes,maximumBytes))
            return std::unexpected("The native automatic adjustment exceeds its analysis budget");
        const auto available=maximumBytes-fixed;
        const auto stripeLimit=std::min<std::size_t>({selected,2048,available/256});
        if (!stripeLimit) return std::unexpected("The native automatic adjustment has no stripe memory budget");
        std::array<std::vector<double>,3> samples;
        if (operation==NativeAutomaticAdjustment::Contrast) samples[0].reserve(selected*3);
        else for (auto& values:samples) values.reserve(selected);
        std::vector<std::size_t> indices;indices.reserve(stripeLimit);
        iiColorManager::NativeColorLayer stripe{"automatic",{0,1,*mode,*depth,false,{}}};
        stripe.samples.bytes.reserve(stripeLimit*colorBytes);

        // Decode one borrowed stripe. RGB and gray retain their working-space
        // values, including HDR; CMYK and Lab use the explicit RGB ICC profile.
        const auto decode=[&]() -> std::expected<iiColorManager::ColorImage,std::string> {
            stripe.samples.width=std::uint32_t(indices.size());
            auto value=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Decode,
                &stripe.samples,nullptr,*depth,false,indices.size(),available});
            if (!value || !value->image)
                return std::unexpected(value ? "The color manager returned no native samples" : value.error().message);
            if (*mode==CM::Rgb || *mode==CM::Gray) return std::move(*value->image);
            auto rgb=iiColorManager::IccColorTransform{}.execute({std::move(*value->image),source,destination,
                CM::Rgb,*intent,encoding.blackPointCompensation});
            if (!rgb) return std::unexpected(rgb.error().message);
            return std::move(*rgb);
        };
        // Traversal is owner-thread synchronous. The callback owns no source
        // data and must finish before the stripe buffers are reused.
        const auto traverse=[&](const auto& process) -> std::expected<void,std::string> {
            indices.clear();stripe.samples.bytes.clear();
            for (std::size_t i=0;i<count;++i) {
                const auto* sample=original.nativeColor->samples.data()+i*stride;
                if (!coverage[i] || !visible(sample)) continue;
                indices.push_back(i);stripe.samples.bytes.insert(stripe.samples.bytes.end(),sample,sample+colorBytes);
                if (indices.size()==stripeLimit) {
                    if (auto status=process();!status) return std::unexpected(status.error());
                    indices.clear();stripe.samples.bytes.clear();
                }
            }
            if (!indices.empty()) if (auto status=process();!status) return std::unexpected(status.error());
            indices.clear();stripe.samples.bytes.clear();return {};
        };
        if (auto analyzed=traverse([&]() -> std::expected<void,std::string> {
            auto image=decode();if (!image) return std::unexpected(image.error());
            const auto imageChannels=*mode==CM::Gray ? 1U : 3U;
            if (image->channels!=imageChannels || image->samples.size()!=indices.size()*imageChannels)
                return std::unexpected("The color manager returned invalid automatic adjustment samples");
            for (std::size_t i=0;i<indices.size();++i) for (unsigned c=0;c<3;++c) {
                const auto value=image->samples[i*imageChannels+(imageChannels==1 ? 0 : c)];
                if (!std::isfinite(value)) return std::unexpected("The automatic adjustment contains a nonfinite sample");
                samples[operation==NativeAutomaticAdjustment::Contrast ? 0 : c].push_back(value);
            }
            return {};
        });!analyzed) return std::unexpected(analyzed.error());
        struct Bounds final {double black=0,white=1,gamma=1;bool constant=true;};
        std::array<Bounds,3> bounds{};
        const auto channelBounds=[&](std::vector<double>& values) {
            Bounds output;if (values.empty()) return output;
            std::sort(values.begin(),values.end());
            const auto last=double(values.size()-1);
            const auto low=std::size_t(std::floor(.001*last));
            const auto high=std::size_t(std::ceil(.999*last));
            output.black=values[low];output.white=values[high];output.constant=!(output.black<output.white);
            if (operation==NativeAutomaticAdjustment::Color && !output.constant) {
                const auto middle=values.size()/2;
                const auto median=values.size()%2 ? values[middle] : std::midpoint(values[middle-1],values[middle]);
                const auto normalized=std::clamp((median-output.black)/(output.white-output.black),0.,1.);
                if (normalized>0 && normalized<1)
                    output.gamma=std::clamp(std::log(normalized)/std::log(.5),.01,100.);
            }
            return output;
        };
        bounds[0]=channelBounds(samples[0]);
        if (operation==NativeAutomaticAdjustment::Contrast) bounds[1]=bounds[2]=bounds[0];
        else {bounds[1]=channelBounds(samples[1]);bounds[2]=channelBounds(samples[2]);}
        // Histogram storage is no longer needed when publishing the pixels.
        for (auto& values:samples) std::vector<double>{}.swap(values);
        NativeRasterColor native;native.alpha=original.nativeColor->alpha;native.samples=original.nativeColor->samples;
        const auto map=[&](double value,unsigned channel) {
            const auto& b=bounds[channel];if (b.constant) return value;
            const auto normalized=std::clamp((value-b.black)/(b.white-b.black),0.,1.);
            return b.gamma==1 ? normalized : std::pow(normalized,1/b.gamma);
        };
        if (auto adjusted=traverse([&]() -> std::expected<void,std::string> {
            auto image=decode();if (!image) return std::unexpected(image.error());
            const auto imageChannels=*mode==CM::Gray ? 1U : 3U;
            if (image->channels!=imageChannels || image->samples.size()!=indices.size()*imageChannels)
                return std::unexpected("The color manager returned invalid automatic adjustment samples");
            std::vector<std::uint8_t> rgbChanged(indices.size());
            for (std::size_t i=0;i<indices.size();++i) for (unsigned c=0;c<imageChannels;++c) {
                auto& value=image->samples[i*imageChannels+c];const auto adjusted=map(value,c);
                if (!std::isfinite(adjusted)) return std::unexpected("The automatic adjustment exceeded its numeric range");
                if (adjusted!=value) rgbChanged[i]=1;
                value=adjusted;
            }
            if (*mode==CM::Cmyk || *mode==CM::Lab) {
                auto converted=iiColorManager::IccColorTransform{}.execute({std::move(*image),destination,source,
                    *mode,*intent,encoding.blackPointCompensation});
                if (!converted) return std::unexpected(converted.error().message);
                image=std::move(*converted);
            }
            auto encoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Encode,
                nullptr,&*image,*depth,false,indices.size(),available});
            if (!encoded || !encoded->native || encoded->native->bytes.size()!=indices.size()*colorBytes)
                return std::unexpected(encoded ? "The color manager returned invalid native samples" : encoded.error().message);
            std::size_t changed=0;
            for (std::size_t i=0;i<indices.size();++i) {
                if (!rgbChanged[i]) continue;
                const auto index=indices[i];auto* sample=native.samples.data()+index*stride;bool different=false;
                for (unsigned c=0;c<channels;++c) {
                    auto* component=sample+std::size_t(c)*width;
                    const auto before=read(component),after=read(encoded->native->bytes.data()+i*colorBytes+std::size_t(c)*width);
                    auto mixed=before;
                    if (width==4 && before!=after) {
                        const auto value=std::lerp(double(std::bit_cast<float>(before)),double(std::bit_cast<float>(after)),
                                                   double(coverage[index])/255.);
                        if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                            return std::unexpected("The automatic HDR adjustment exceeds its numeric range");
                        mixed=std::bit_cast<std::uint32_t>(static_cast<float>(value));
                    } else if (width!=4) mixed=(before*(255U-coverage[index])+after*coverage[index]+127U)/255U;
                    if (mixed!=before) {write(component,mixed);different=true;}
                }
                if (!different) continue;
                indices[changed]=index;
                std::copy_n(sample,colorBytes,stripe.samples.bytes.data()+changed*colorBytes);++changed;
            }
            indices.resize(changed);stripe.samples.bytes.resize(changed*colorBytes);
            if (changed) {
                stripe.samples.width=std::uint32_t(changed);
                const auto inputBytes=changed*(sizeof(std::size_t)+colorBytes);
                if (inputBytes>=available) return std::unexpected("The automatic adjustment exceeds its working budget");
                auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},*mode,*depth,CM::Rgb,CD::U8,
                    &source,&destination,*intent,encoding.blackPointCompensation,1,changed,available-inputBytes,true});
                if (!displayed) return std::unexpected(displayed.error().message);
                const auto& rgb=displayed->front().samples.bytes;
                if (rgb.size()!=changed*3) return std::unexpected("The color manager returned an invalid automatic adjustment preview");
                for (std::size_t i=0;i<changed;++i) {
                    auto& pixel=result.pixels.pixels[indices[i]];
                    pixel=(pixel&0xff000000U)|(std::uint32_t(rgb[i*3])<<16)|(std::uint32_t(rgb[i*3+1])<<8)|rgb[i*3+2];
                }
            }
            return {};
        });!adjusted) return std::unexpected(adjusted.error());
        native.preview=result.pixels.pixels;
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native automatic adjustment");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native automatic adjustment failed: ")+e.what());}
}

#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
std::expected<RasterAsset,std::string>
prepare_native_mask_preview_edit(const RasterAsset& original,std::string replacementId,
                                 ::RasterLayer edited,std::size_t maximumBytes)
{
    try {
        if (!original.nativeMask || original.nativeColor || original.scene3D || replacementId.empty() || !maximumBytes ||
            original.pixels.width<=0 || original.pixels.height<=0 ||
            edited.width!=original.pixels.width || edited.height!=original.pixels.height ||
            edited.pixels.size()!=original.pixels.pixels.size() || original.nativeMask->preview!=original.pixels.pixels)
            return std::unexpected("The native mask edit source is invalid or stale");
        const auto depth=original.nativeMask->depth;
        const unsigned width=depth==DocumentSampleDepth::U8 ? 1U : depth==DocumentSampleDepth::U16 ? 2U :
                             depth==DocumentSampleDepth::F32 ? 4U : 0U;
        std::size_t bytes=0,previewBytes=0,required=0;
        if (!width || !multiply(edited.pixels.size(),width,bytes) || bytes!=original.nativeMask->samples.size() ||
            !multiply(edited.pixels.size(),2*sizeof(std::uint32_t),previewBytes) ||
            !add(required,bytes,maximumBytes) || !add(required,previewBytes,maximumBytes))
            return std::unexpected("The native mask edit exceeds its memory budget");
        NativeMaskCoverage mask=*original.nativeMask;
        for (std::size_t i=0;i<edited.pixels.size();++i) {
            const auto pixel=edited.pixels[i];
            const auto originalPixel=original.pixels.pixels[i];
            if (pixel==(originalPixel|0xff000000U)) {edited.pixels[i]=originalPixel;continue;}
            const auto alpha=double(pixel>>24)/255.;
            const auto luminance=(.2126*double((pixel>>16)&255U)+.7152*double((pixel>>8)&255U)+
                                  .0722*double(pixel&255U))/255.;
            const auto coverage=std::clamp(alpha*luminance,0.,1.);
            const auto bits=width==1 ? std::uint32_t(std::lround(coverage*255.)) :
                width==2 ? std::uint32_t(std::lround(coverage*65535.)) :
                std::bit_cast<std::uint32_t>(static_cast<float>(coverage));
            for (unsigned b=0;b<width;++b) mask.samples[i*width+b]=std::uint8_t(bits>>(8*b));
            const auto stored=nativeMaskCoverageAt(mask,i);
            if (!stored) return std::unexpected("The native mask edit produced invalid coverage");
            const auto gray=std::uint32_t(std::lround(*stored*255.));
            edited.pixels[i]=(originalPixel&0xff000000U)|gray*0x010101U;
        }
        mask.preview=edited.pixels;
        RasterAsset result;result.id=std::move(replacementId);result.pixels=std::move(edited);
        result.nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(mask));return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native mask editing");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native mask editing failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_mask_fill(const RasterAsset& original,std::string replacementId,
                         std::span<const std::uint8_t> coverage,double background,std::size_t maximumBytes)
{
    try {
        if (!original.nativeMask || original.nativeColor || original.scene3D || replacementId.empty() ||
            !std::isfinite(background) || background<0 || background>1 || !maximumBytes ||
            original.pixels.width<=0 || original.pixels.height<=0 ||
            original.nativeMask->preview!=original.pixels.pixels || coverage.size()!=original.pixels.pixels.size())
            return std::unexpected("The native mask fill source is invalid or stale");
        const auto depth=original.nativeMask->depth;
        const unsigned width=depth==DocumentSampleDepth::U8 ? 1U : depth==DocumentSampleDepth::U16 ? 2U :
                             depth==DocumentSampleDepth::F32 ? 4U : 0U;
        std::size_t bytes=0,previewBytes=0,required=0;
        if (!width || !multiply(coverage.size(),width,bytes) || bytes!=original.nativeMask->samples.size() ||
            !multiply(coverage.size(),2*sizeof(std::uint32_t),previewBytes) ||
            !add(required,bytes,maximumBytes) || !add(required,previewBytes,maximumBytes))
            return std::unexpected("The native mask fill exceeds its memory budget");
        NativeMaskCoverage mask=*original.nativeMask;
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        for (std::size_t i=0;i<coverage.size();++i) {
            if (!coverage[i]) continue;
            const auto before=nativeMaskCoverageAt(mask,i);
            if (!before) return std::unexpected("The native mask contains invalid coverage");
            if (*before==background) continue;
            const auto amount=double(coverage[i])/255.0;
            const auto value=std::clamp(*before+(background-*before)*amount,0.0,1.0);
            const auto bits=width==1 ? std::uint32_t(std::lround(value*255.)) :
                width==2 ? std::uint32_t(std::lround(value*65535.)) :
                std::bit_cast<std::uint32_t>(static_cast<float>(value));
            for (unsigned b=0;b<width;++b) mask.samples[i*width+b]=std::uint8_t(bits>>(8*b));
            const auto stored=nativeMaskCoverageAt(mask,i);
            if (!stored) return std::unexpected("The native mask fill produced invalid coverage");
            const auto gray=std::uint32_t(std::lround(*stored*255.));
            result.pixels.pixels[i]=(result.pixels.pixels[i]&0xff000000U)|gray*0x010101U;
        }
        mask.preview=result.pixels.pixels;
        result.nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(mask));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native mask fill");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native mask fill failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_mask_alpha_edit(const RasterAsset& original,std::string replacementId,
                               const ::RasterLayer& edited,std::size_t maximumBytes)
{
    try {
        if (!original.nativeMask || original.nativeColor || original.scene3D || replacementId.empty() || !maximumBytes ||
            original.pixels.width<=0 || original.pixels.height<=0 || edited.width!=original.pixels.width ||
            edited.height!=original.pixels.height || edited.pixels.size()!=original.pixels.pixels.size() ||
            original.nativeMask->preview!=original.pixels.pixels)
            return std::unexpected("The native alpha-mask edit source is invalid or stale");
        std::size_t previews=0,required=0;
        if (!multiply(edited.pixels.size(),2*sizeof(std::uint32_t),previews) ||
            !add(required,previews,maximumBytes) || !add(required,original.nativeMask->samples.size(),maximumBytes))
            return std::unexpected("The native alpha-mask edit exceeds its memory budget");
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        NativeMaskCoverage mask=*original.nativeMask;
        for (std::size_t i=0;i<edited.pixels.size();++i) {
            const auto pixel=edited.pixels[i];
            const auto gray=(0.2126*((pixel>>16)&255U)+0.7152*((pixel>>8)&255U)+0.0722*(pixel&255U))/255.;
            const auto alpha=std::uint32_t(std::lround(double(pixel>>24)*gray));
            result.pixels.pixels[i]=(result.pixels.pixels[i]&0x00ffffffU)|(alpha<<24);
        }
        mask.preview=result.pixels.pixels;
        result.nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(mask));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native alpha-mask editing");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native alpha-mask editing failed: ")+e.what());}
}
#endif

std::expected<RasterAsset,std::string>
prepare_native_alpha_mask(const DocumentColorEncoding& encoding,const RasterAsset& original,
                          std::string replacementId,std::span<const double> coverage,
                          std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        if (!mode || !depth || !maximumBytes || replacementId.empty() || !original.nativeColor || original.scene3D ||
            original.pixels.width<=0 || original.pixels.height<=0 ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb) ||
            original.nativeColor->preview!=original.pixels.pixels)
            return std::unexpected("The native mask source is invalid or stale");
        std::size_t count=0;
        if (!multiply(std::size_t(original.pixels.width),std::size_t(original.pixels.height),count) ||
            count!=original.pixels.pixels.size() || coverage.size()!=count)
            return std::unexpected("The native mask extent is invalid");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto colorBytes=std::size_t(channels)*width;
        const auto oldStride=colorBytes+(original.nativeColor->alpha ? width : 0U);
        std::size_t oldBytes=0;
        if (!multiply(count,oldStride,oldBytes) || oldBytes!=original.nativeColor->samples.size())
            return std::unexpected("The native mask source has invalid channel storage");
        bool hasAlpha=original.nativeColor->alpha;
        for (const auto value:coverage) {
            if (!std::isfinite(value) || value<0 || value>1)
                return std::unexpected("The native mask coverage is invalid");
            hasAlpha=hasAlpha || value!=1;
        }
        const auto stride=colorBytes+(hasAlpha ? width : 0U);
        std::size_t sampleBytes=0,previewBytes=0,required=0;
        if (!multiply(count,stride,sampleBytes) || !multiply(count,2*sizeof(std::uint32_t),previewBytes) ||
            !add(required,sampleBytes,maximumBytes) || !add(required,previewBytes,maximumBytes))
            return std::unexpected("The native mask exceeds its memory budget");
        RasterAsset result;result.id=std::move(replacementId);result.pixels=original.pixels;
        NativeRasterColor native;native.alpha=hasAlpha;native.samples.resize(sampleBytes);
        static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
        for (std::size_t i=0;i<count;++i) {
            const auto* source=original.nativeColor->samples.data()+i*oldStride;
            auto* destination=native.samples.data()+i*stride;
            std::copy_n(source,colorBytes,destination);
            double alpha=1;unsigned oldPreview=255;
            if (original.nativeColor->alpha) {
                std::uint32_t bits=0;
                for (unsigned byte=0;byte<width;++byte) bits|=std::uint32_t(source[colorBytes+byte])<<(8*byte);
                if (width==1) {alpha=double(bits)/255.;oldPreview=bits;}
                else if (width==2) {alpha=double(bits)/65535.;oldPreview=(bits*255U+32767U)/65535U;}
                else {
                    alpha=std::bit_cast<float>(bits);
                    if (!std::isfinite(alpha) || alpha<0 || alpha>1)
                        return std::unexpected("The native mask source has invalid alpha");
                    oldPreview=unsigned(std::lround(alpha*255.));
                }
            }
            if ((original.pixels.pixels[i]>>24)!=oldPreview)
                return std::unexpected("The native mask source has inconsistent alpha");
            unsigned preview=255;
            if (hasAlpha) {
                std::uint32_t bits=0;
                if (coverage[i]==1 && original.nativeColor->alpha) {
                    for (unsigned byte=0;byte<width;++byte) bits|=std::uint32_t(source[colorBytes+byte])<<(8*byte);
                } else if (width==1) bits=std::uint32_t(std::lround(alpha*coverage[i]*255.));
                else if (width==2) bits=std::uint32_t(std::lround(alpha*coverage[i]*65535.));
                else bits=std::bit_cast<std::uint32_t>(static_cast<float>(alpha*coverage[i]));
                for (unsigned byte=0;byte<width;++byte) destination[colorBytes+byte]=std::uint8_t(bits>>(8*byte));
                if (width==1) preview=bits;
                else if (width==2) preview=(bits*255U+32767U)/65535U;
                else preview=unsigned(std::lround(double(std::bit_cast<float>(bits))*255.));
            }
            result.pixels.pixels[i]=(result.pixels.pixels[i]&0x00ffffffU)|(std::uint32_t(preview)<<24);
        }
        native.preview=result.pixels.pixels;
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for the native mask");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native mask failed: ")+e.what());}
}

std::expected<RasterAsset,std::string>
prepare_native_transformed_selection(const DocumentColorEncoding& encoding,const RasterAsset& original,
    std::string replacementId,std::span<const std::uint8_t> selection,CanvasRegion output,
    const ::AffineTransform& targetToSource,bool bilinear,std::size_t maximumBytes)
{
    try {
        const auto mode=color_mode(encoding.model);const auto depth=color_depth(encoding.depth);
        const auto intent=color_intent(encoding.intent);
        if (!mode || !depth || !intent || !maximumBytes || replacementId.empty() || !original.nativeColor ||
            original.scene3D || original.pixels.width<=0 || original.pixels.height<=0 ||
            original.nativeColor->preview!=original.pixels.pixels || output.extent.width<=0 || output.extent.height<=0 ||
            (*depth==CD::F32 && *mode!=CM::Gray && *mode!=CM::Rgb) ||
            !std::isfinite(targetToSource.m11) || !std::isfinite(targetToSource.m12) ||
            !std::isfinite(targetToSource.m21) || !std::isfinite(targetToSource.m22) ||
            !std::isfinite(targetToSource.translationX) || !std::isfinite(targetToSource.translationY))
            return std::unexpected("The native transform source or mapping is invalid");
        const auto sourceCount=original.pixels.pixels.size();
        if (std::uint64_t(original.pixels.width)*original.pixels.height!=sourceCount || selection.size()!=sourceCount)
            return std::unexpected("The native transform selection has invalid dimensions");
        std::size_t count=0;
        if (!multiply(std::size_t(output.extent.width),std::size_t(output.extent.height),count))
            return std::unexpected("The native transform output is too large");
        const unsigned channels=*mode==CM::Gray ? 1U : *mode==CM::Cmyk ? 4U : 3U;
        const unsigned width=*depth==CD::U8 ? 1U : *depth==CD::U16 ? 2U : 4U;
        const auto colorBytes=std::size_t(channels)*width;
        const auto sourceStride=colorBytes+(original.nativeColor->alpha ? width : 0U),stride=colorBytes+width;
        std::size_t sourceBytes=0,outputBytes=0,previewBytes=0,fixed=0;
        if (!multiply(sourceCount,sourceStride,sourceBytes) || sourceBytes!=original.nativeColor->samples.size() ||
            !multiply(count,stride,outputBytes) || !multiply(count,2*sizeof(std::uint32_t),previewBytes) ||
            !add(fixed,outputBytes,maximumBytes) || !add(fixed,previewBytes,maximumBytes))
            return std::unexpected("The native transform exceeds its memory budget");
        iiColorManager::ProfileData working{encoding.working.id,encoding.working.bytes};
        iiColorManager::ProfileData preview{encoding.preview.id,encoding.preview.bytes};
        for (const auto* profile:{&working,&preview})
            if (!add(fixed,profile->id.size(),maximumBytes) || !add(fixed,profile->bytes.size(),maximumBytes))
                return std::unexpected("The native transform profiles exceed its memory budget");
        if (!profile_matches(working,*mode) || !profile_matches(preview,CM::Rgb))
            return std::unexpected("The native transform profiles are incompatible");
        const auto read=[width](const std::uint8_t* p) {
            std::uint32_t bits=0;for (unsigned b=0;b<width;++b) bits|=std::uint32_t(p[b])<<(8*b);
            return width==1 ? double(bits)/255. : width==2 ? double(bits)/65535. : double(std::bit_cast<float>(bits));
        };
        const auto write=[width](std::uint8_t* p,double value,bool alpha) {
            if (!std::isfinite(value) || (alpha && (value<0 || value>1)) ||
                (width==4 && std::abs(value)>std::numeric_limits<float>::max())) return false;
            const auto bits=width==1 ? std::uint32_t(std::lround(std::clamp(value,0.,1.)*255.)) :
                width==2 ? std::uint32_t(std::lround(std::clamp(value,0.,1.)*65535.)) :
                std::bit_cast<std::uint32_t>(static_cast<float>(value));
            for (unsigned b=0;b<width;++b) p[b]=std::uint8_t(bits>>(8*b));
            return true;
        };
        const auto sourceAt=[&](std::size_t i) {return original.nativeColor->samples.data()+i*sourceStride;};
        const auto alphaAt=[&](std::size_t i) {return original.nativeColor->alpha ? read(sourceAt(i)+colorBytes) : 1.;};
        bool any=false;
        for (std::size_t i=0;i<sourceCount;++i) if (selection[i] && alphaAt(i)>0) {any=true;break;}
        if (!any) return std::unexpected("The selection contains no visible native pixels");
        std::vector<std::uint8_t> values(outputBytes,0);
        for (int y=0;y<output.extent.height;++y) for (int x=0;x<output.extent.width;++x) {
            const auto index=std::size_t(y)*output.extent.width+x;
            const auto tx=std::int64_t(output.origin.x)+x,ty=std::int64_t(output.origin.y)+y;
            auto* destination=values.data()+index*stride;
            double backAlpha=0;
            if (tx>=0 && ty>=0 && tx<original.pixels.width && ty<original.pixels.height) {
                const auto sourceIndex=std::size_t(ty)*original.pixels.width+std::size_t(tx);
                const auto* source=sourceAt(sourceIndex);
                std::copy_n(source,colorBytes,destination);
                const auto oldAlpha=alphaAt(sourceIndex);
                backAlpha=oldAlpha*(1.-double(selection[sourceIndex])/255.);
                if (!selection[sourceIndex] && original.nativeColor->alpha)
                    std::copy_n(source+colorBytes,width,destination+colorBytes);
                else if (!write(destination+colorBytes,backAlpha,true)) return std::unexpected("Invalid native alpha");
            }
            const auto sx=targetToSource.m11*(double(tx)+.5)+targetToSource.m21*(double(ty)+.5)+targetToSource.translationX;
            const auto sy=targetToSource.m12*(double(tx)+.5)+targetToSource.m22*(double(ty)+.5)+targetToSource.translationY;
            if (!std::isfinite(sx) || !std::isfinite(sy)) return std::unexpected("Native transform coordinates are invalid");
            double movedAlpha=0;std::array<double,4> movedColor{};
            const auto accumulate=[&](double px,double py,double weight) {
                if (weight<=0 || px<0 || py<0 || px>=original.pixels.width || py>=original.pixels.height) return;
                const auto at=std::size_t(py)*original.pixels.width+std::size_t(px);
                const auto alpha=alphaAt(at)*(double(selection[at])/255.)*weight;
                if (alpha<=0) return;
                movedAlpha+=alpha;const auto* source=sourceAt(at);
                for (unsigned c=0;c<channels;++c) movedColor[c]+=read(source+std::size_t(c)*width)*alpha;
            };
            if (!bilinear) accumulate(std::floor(sx),std::floor(sy),1);
            else {
                const auto px=std::floor(sx-.5),py=std::floor(sy-.5);
                const auto fx=sx-.5-px,fy=sy-.5-py;
                accumulate(px,py,(1-fx)*(1-fy));accumulate(px+1,py,fx*(1-fy));
                accumulate(px,py+1,(1-fx)*fy);accumulate(px+1,py+1,fx*fy);
            }
            if (movedAlpha<=0) continue;
            movedAlpha=std::clamp(movedAlpha,0.,1.);
            const auto alpha=movedAlpha+backAlpha*(1-movedAlpha);
            for (unsigned c=0;c<channels;++c) {
                const auto back=read(destination+std::size_t(c)*width);
                const auto value=(movedColor[c]+back*backAlpha*(1-movedAlpha))/alpha;
                if (!write(destination+std::size_t(c)*width,value,false))
                    return std::unexpected("The transformed native color exceeds its range");
            }
            if (!write(destination+colorBytes,alpha,true)) return std::unexpected("Invalid transformed native alpha");
        }
        RasterAsset result;result.id=std::move(replacementId);
        result.pixels.width=output.extent.width;result.pixels.height=output.extent.height;
        result.pixels.pixels.resize(count);
        constexpr std::size_t stripeLimit=8192;
        for (std::size_t first=0;first<count;) {
            const auto length=std::min(stripeLimit,count-first);
            std::size_t stripeBytes=0;
            if (!multiply(length,stride,stripeBytes) || stripeBytes>maximumBytes-fixed)
                return std::unexpected("The native transform preview exceeds its working budget");
            iiColorManager::NativeColorLayer stripe{"transform",{std::uint32_t(length),1,*mode,*depth,true,{}}};
            stripe.samples.bytes.assign(values.begin()+first*stride,values.begin()+(first+length)*stride);
            auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},*mode,*depth,CM::Rgb,CD::U8,
                &working,&preview,*intent,encoding.blackPointCompensation,1,length,maximumBytes-fixed-stripeBytes,true});
            if (!displayed) return std::unexpected(displayed.error().message);
            const auto& rgba=displayed->front().samples.bytes;
            if (rgba.size()!=length*4) return std::unexpected("The native transform preview is invalid");
            for (std::size_t i=0;i<length;++i)
                result.pixels.pixels[first+i]=(std::uint32_t(rgba[4*i+3])<<24)|(std::uint32_t(rgba[4*i])<<16)|
                    (std::uint32_t(rgba[4*i+1])<<8)|rgba[4*i+2];
            first+=length;
        }
        NativeRasterColor color{true,std::move(values),result.pixels.pixels};
        result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(color));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native pixel transformation");}
      catch (const std::exception& e) {return std::unexpected(std::string("Native pixel transformation failed: ")+e.what());}
}
} // namespace congregation::native

#include "ColorModeConversion.h"

#include <iiColorManager/ColorManagement.h>
#include <iiColorManager/NativeColorSamples.h>
#include <iiColorManager/NativeLayerConversion.h>
#include <Document/CanvasSampling.h>
#include <Render/FrameRenderer.h>
#include <Validation/Validation.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
using Mode=iiColorManager::DocumentColorMode;

// The caller owns both ICC profiles. This operation measures the process
// primaries in D50 Lab without looking up any host profile or ink catalog.
std::expected<std::vector<iiColorManager::Ink>,std::string> processInks(
    DocumentColorModel model,const DocumentColorProfile& working,const DocumentColorProfile& lab,
    DocumentRenderingIntent intent,bool blackPoint)
{
    iiColorManager::ColorImage primaries;
    primaries.height=1;
    std::vector<std::string> names;
    if (model==DocumentColorModel::Rgb) {
        primaries.width=3;primaries.channels=3;primaries.mode=Mode::Rgb;
        primaries.samples={0,1,1, 1,0,1, 1,1,0};names={"Cyan","Magenta","Yellow"};
    } else if (model==DocumentColorModel::Cmyk) {
        primaries.width=4;primaries.channels=4;primaries.mode=Mode::Cmyk;
        primaries.samples={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};names={"Cyan","Magenta","Yellow","Black"};
    } else if (model==DocumentColorModel::Gray) {
        primaries.width=1;primaries.channels=1;primaries.mode=Mode::Gray;
        primaries.samples={0};names={"Black"};
    } else return std::unexpected("The process color mode has no spot-ink mapping");
    using I=iiColorManager::RenderingIntent;
    const auto mapped=intent==DocumentRenderingIntent::Perceptual ? I::Perceptual :
        intent==DocumentRenderingIntent::Saturation ? I::Saturation :
        intent==DocumentRenderingIntent::Absolute ? I::AbsoluteColorimetric : I::RelativeColorimetric;
    auto measured=iiColorManager::IccColorTransform{}.execute({std::move(primaries),
        {working.id,working.bytes},{lab.id,lab.bytes},Mode::Lab,mapped,blackPoint});
    if (!measured || measured->samples.size()!=names.size()*3)
        return std::unexpected(measured ? "The ink measurements are invalid" : measured.error().message);
    std::vector<iiColorManager::Ink> result;result.reserve(names.size());
    for (std::size_t i=0;i<names.size();++i)
        result.push_back({std::move(names[i]),{measured->samples[3*i],measured->samples[3*i+1],measured->samples[3*i+2]},
                          {{0,0},{1,1}}});
    return result;
}

// Decode bounded little-endian process samples. The caller has already
// validated the full storage and supplies the exact channel and byte stride.
double sample(const NativeRasterColor& source,std::size_t index,unsigned bytes)
{
    std::uint32_t value=0;
    for (unsigned i=0;i<bytes;++i) value|=std::uint32_t(source.samples[index*bytes+i])<<(8*i);
    return bytes==1 ? double(value)/255. : bytes==2 ? double(value)/65535. : double(std::bit_cast<float>(value));
}
void store(std::vector<std::uint8_t>& output,std::size_t index,unsigned bytes,double value)
{
    if (!std::isfinite(value) || (bytes==4 && std::abs(value)>std::numeric_limits<float>::max()))
        throw std::range_error("The flattened sample exceeds its numeric range");
    const auto max=bytes==1 ? 255U : 65535U;
    const auto bits=bytes==4 ? std::bit_cast<std::uint32_t>(static_cast<float>(value)) :
        std::uint32_t(std::lround(std::clamp(value,0.,1.)*max));
    for (unsigned i=0;i<bytes;++i) output[index*bytes+i]=std::uint8_t(bits>>(8*i));
}
}

static std::expected<ColorModeConversionPlan,std::string> prepare_flattened_color(
    const Document& document,const DocumentColorProfile& legacySrgb,const DocumentColorProfile& labProfile,
    ColorModeConversionLimits limits,std::string layerId,std::string assetPrefix,bool multichannel)
{
    try {
        if (!validate(document).ok() || document.canvasMode!=CanvasMode::Finite || !document.artboards.empty() ||
            layerId.empty() || assetPrefix.empty() || findLayer(document,layerId) ||
            !limits.maximumAssets || !limits.maximumPixels || !limits.maximumBytes || !document.timeline.frameCount)
            return std::unexpected("Color flattening requires a valid finite document and bounded output");
        const auto sourceModel=document.colorEncoding ? document.colorEncoding->model : DocumentColorModel::Rgb;
        const auto depth=document.colorEncoding ? document.colorEncoding->depth : DocumentSampleDepth::U8;
        if (sourceModel==DocumentColorModel::Multichannel || (multichannel && depth==DocumentSampleDepth::F32) ||
            (!multichannel && !document.colorEncoding))
            return std::unexpected("The source mode cannot use this flattening operation");
        for (const auto& layer:document.layers)
            if (hasLayerLock(document.relations.locks.effective(document,layerProperties(layer).id),LayerLock::Structure))
                return std::unexpected("A layer to be flattened is structurally locked");
        for (const auto& group:document.relations.locks.groups())
            if (hasLayerLock(group.flags,LayerLock::Structure)) return std::unexpected("A layer group is structurally locked");
        const auto count=std::uint64_t(document.extent.width)*std::uint64_t(document.extent.height);
        const auto frames=std::uint64_t(document.timeline.frameCount);
        if (!count || count>limits.maximumPixels || frames>limits.maximumPixels/count ||
            frames>limits.maximumAssets || frames>limits.maximumReferenceChecks ||
            !color_reference_work_within(document,limits.maximumReferenceChecks,2))
            return std::unexpected("Color flattening exceeds its all-frame budget");
        const auto working=document.colorEncoding ? document.colorEncoding->working : legacySrgb;
        const auto preview=document.colorEncoding ? document.colorEncoding->preview : legacySrgb;
        DocumentColorEncoding encoding=document.colorEncoding.value_or(DocumentColorEncoding{});
        encoding.model=multichannel ? DocumentColorModel::Multichannel : sourceModel;encoding.depth=depth;
        encoding.working=working;encoding.preview=preview;
        if (document.colorEncoding) {
            encoding.intent=document.colorEncoding->intent;
            encoding.blackPointCompensation=document.colorEncoding->blackPointCompensation;
        }
        const bool alphaChannels=multichannel && sourceModel==DocumentColorModel::Lab;
        std::vector<iiColorManager::Ink> inks;
        if (alphaChannels) {
            for (const auto* name:{"Lightness","a","b"}) {
                DocumentColorChannel channel;channel.kind=DocumentChannelKind::Alpha;channel.name=name;
                encoding.channels.push_back(std::move(channel));
            }
        } else if (multichannel) {
            auto measured=processInks(sourceModel,working,labProfile,encoding.intent,encoding.blackPointCompensation);
            if (!measured) return std::unexpected(measured.error());
            inks=std::move(*measured);
            for (const auto& ink:inks) {
                DocumentColorChannel channel;channel.kind=DocumentChannelKind::Spot;channel.name=ink.name;channel.lab=ink.lab;
                for (const auto& point:ink.curve) channel.curve.push_back({point.input,point.output});
                encoding.channels.push_back(std::move(channel));
            }
        }
        const auto channels=documentColorChannels(encoding);
        const auto width=depth==DocumentSampleDepth::U8 ? 1U : depth==DocumentSampleDepth::U16 ? 2U : 4U;
        const auto bytesPerPixel=std::size_t(channels)*width+2*sizeof(std::uint32_t);
        if (!channels || count>std::numeric_limits<std::size_t>::max()/bytesPerPixel)
            return std::unexpected("Flattened raster dimensions exceed the address space");
        const auto perFrame=std::size_t(count)*bytesPerPixel;
        if (perFrame>limits.maximumBytes || frames>limits.maximumBytes/perFrame)
            return std::unexpected("Color flattening exceeds its memory budget");
        // Composite ordinary native raster layers directly in their working
        // channels. A raster mask is evaluated at document pixel centers so
        // unlinked or transformed coverage need not pass through RGB8.
        // Other effects and blend modes still need an equivalent native
        // precision evaluator before they can be flattened.
        const bool nativeDocument=bool(document.colorEncoding);
        if (document.colorEncoding) {
            if (document.layers.size() && (count>limits.maximumReferenceChecks/document.layers.size() ||
                 frames>limits.maximumReferenceChecks/count/document.layers.size()))
                return std::unexpected("Native color flattening exceeds its work budget");
            // Source-over is associative for a fully opaque, unmasked group;
            // both pass-through and isolated default groups can therefore be
            // flattened in canonical layer order without reducing precision.
            for (const auto& group:document.relations.groups.groups())
                if ((group.mask && group.mask->enabled) ||
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
                    (group.vectorMask && group.vectorMask->enabled) ||
#endif
                    group.appearance!=LayerGroupAppearance{})
                    return std::unexpected("This group needs a native-precision compositor before conversion");
            for (const auto& layer:document.layers) {
                const auto& p=layerProperties(layer);
                auto unsupported=p.appearance;
                unsupported.rasterMask.reset();unsupported.fillOpacity=1;
                if ((!std::holds_alternative<StaticBitmapLayer>(layer) && !std::holds_alternative<DynamicBitmapLayer>(layer)) ||
                    p.artboardId || p.blendMode!=RasterBlendMode::SourceOver || unsupported!=LayerAppearance{})
                    return std::unexpected("Native color appearance needs a native-precision compositor before conversion");
            }
        }
        auto candidate=document;
        candidate.layers.clear();candidate.frames.clear();candidate.artboards.clear();
        SelectionLayerRelations relations;
        relations.selections=candidate.relations.selections;
        relations.guides=candidate.relations.guides;
        candidate.relations=std::move(relations);
        // Encoding changes cannot reinterpret an unrelated native raster.
        // When the encoding is unchanged, retain detached assets and assets
        // still referenced outside removed layers. Only layer-owned inputs
        // with no remaining references are eligible for removal.
        for (auto it=candidate.assets.begin();it!=candidate.assets.end();) {
            const auto* raster=std::get_if<RasterAsset>(&*it);
            if (raster && raster->nativeColor) {
                const auto remaining=assetReferences(candidate,raster->id);
                if (multichannel) {
                    if (!remaining.empty())
                        return std::unexpected("A retained asset still references the previous native color encoding");
                    it=candidate.assets.erase(it);
                } else if (remaining.empty() && !assetReferences(document,raster->id).empty())
                    it=candidate.assets.erase(it);
                else ++it;
            } else ++it;
        }
        std::vector<FrameIndex> keys;std::vector<std::string> assetIds;
        std::shared_ptr<const NativeRasterColor> previous;
        std::uint64_t maskWork=0;
        constexpr std::size_t stripeLimit=4096;
        for (FrameIndex frame=0;frame<document.timeline.frameCount;++frame) {
            struct Input final {
                const RasterAsset* raster;
                AffineTransform inverse;
                double opacity;
                std::vector<double> mask;
            };
            std::vector<Input> inputs;
            std::size_t maskBytes=0;
            FrameRenderResult rendered;
            if (nativeDocument) {
                inputs.reserve(document.layers.size());
                for (const auto& layer:document.layers) {
                    const auto sampled=sampleLayerAt(document,layer,frame);
                    if (!sampled.visible || sampled.opacity==0) continue;
                    auto group=document.relations.groups.groupOf(layerProperties(layer).id);
                    bool visible=true;std::size_t nesting=0;
                    while (!group.empty()) {
                        if (++nesting>document.relations.groups.groups().size())
                            return std::unexpected("The native layer group nesting is invalid");
                        const auto* parent=document.relations.groups.find(group);
                        if (!parent) return std::unexpected("The native layer group is unavailable");
                        visible=visible && parent->visible;group=parent->parentId;
                    }
                    if (!visible) continue;
                    const auto* asset=resolveAssetAt(document,layer,frame);
                    if (!asset) continue;
                    const auto* source=std::get_if<RasterAsset>(asset);
                    if (!source || !source->nativeColor || source->scene3D)
                        return std::unexpected("A frame has no native color channels");
                    const auto stride=std::size_t(channels+unsigned(source->nativeColor->alpha))*width;
                    const auto sourceCount=source->pixels.pixels.size();
                    if (sourceCount>std::numeric_limits<std::size_t>::max()/stride ||
                        source->nativeColor->samples.size()!=sourceCount*stride)
                        return std::unexpected("The native frame channel storage is invalid");
                    const auto& t=sampled.transform;const auto determinant=t.m11*t.m22-t.m12*t.m21;
                    if (!std::isfinite(determinant) || determinant==0 || !std::isfinite(sampled.opacity))
                        return std::unexpected("A native layer transform is invalid");
                    AffineTransform inverse{t.m22/determinant,-t.m12/determinant,-t.m21/determinant,t.m11/determinant,0,0};
                    inverse.translationX=-(inverse.m11*t.translationX+inverse.m21*t.translationY);
                    inverse.translationY=-(inverse.m12*t.translationX+inverse.m22*t.translationY);
                    if (!std::isfinite(inverse.m11) || !std::isfinite(inverse.m12) || !std::isfinite(inverse.m21) ||
                        !std::isfinite(inverse.m22) || !std::isfinite(inverse.translationX) || !std::isfinite(inverse.translationY))
                        return std::unexpected("A native layer transform exceeds the finite range");
                    Input input{source,inverse,sampled.opacity*layerProperties(layer).appearance.fillOpacity,{}};
                    const auto& mask=layerProperties(layer).appearance.rasterMask;
                    if (mask && mask->enabled) {
                        const auto spare=limits.maximumBytes-perFrame*std::size_t(frames);
                        if (count>std::numeric_limits<std::size_t>::max()/sizeof(double) ||
                            maskBytes>spare || count*sizeof(double)>spare-maskBytes ||
                            maskWork>=limits.maximumReferenceChecks)
                            return std::unexpected("Native mask flattening exceeds its working budget");
                        auto coverage=renderRasterMaskCoverageRegion(document,layerProperties(layer).id,frame,
                            canvasRegion(document),std::size_t(count),limits.maximumReferenceChecks-maskWork);
                        if (!coverage.ok() || coverage.coverage.size()!=count)
                            return std::unexpected(coverage.message.empty() ? "Cannot evaluate the native layer mask" : coverage.message);
                        maskWork+=coverage.workUnits;maskBytes+=std::size_t(count)*sizeof(double);
                        input.mask=std::move(coverage.coverage);
                    }
                    inputs.push_back(std::move(input));
                }
            } else {
                rendered=renderFrame(document,frame);
                if (!rendered.ok() || rendered.origin!=CanvasOrigin{} || rendered.pixels.width!=document.extent.width ||
                    rendered.pixels.height!=document.extent.height || rendered.pixels.pixels.size()!=count)
                    return std::unexpected(rendered.message.empty() ? "Cannot flatten the source frame" : rendered.message);
            }
            RasterAsset output;output.id=assetPrefix+":"+std::to_string(frame);
            if (findAsset(document,output.id) || findAudioAsset(document,output.id))
                return std::unexpected("A generated multichannel asset ID already exists");
            output.pixels.width=document.extent.width;output.pixels.height=document.extent.height;
            output.pixels.pixels.resize(std::size_t(count));
            NativeRasterColor native;native.samples.resize(std::size_t(count)*channels*width);
            for (std::size_t first=0;first<count;) {
                const auto length=std::min(stripeLimit,std::size_t(count)-first);
                iiColorManager::ColorImage image;image.width=std::uint32_t(length);image.height=1;
                image.channels=channels;image.mode=sourceModel==DocumentColorModel::Gray ? Mode::Gray :
                    sourceModel==DocumentColorModel::Cmyk ? Mode::Cmyk : sourceModel==DocumentColorModel::Lab ? Mode::Lab : Mode::Rgb;
                image.samples.resize(length*channels);
                for (std::size_t p=0;p<length;++p) {
                    const auto index=first+p;
                    for (unsigned c=0;c<channels;++c) {
                        const auto paper=sourceModel==DocumentColorModel::Cmyk ? 0. : sourceModel==DocumentColorModel::Lab && c>0 ? 128./255. : 1.;
                        image.samples[p*channels+c]=paper;
                    }
                    if (nativeDocument) {
                        const auto x=double(index%std::size_t(document.extent.width))+.5;
                        const auto y=double(index/std::size_t(document.extent.width))+.5;
                        for (const auto& input:inputs) {
                            const auto& t=input.inverse;
                            const auto sx=t.m11*x+t.m21*y+t.translationX,sy=t.m12*x+t.m22*y+t.translationY;
                            if (!std::isfinite(sx) || !std::isfinite(sy) || sx<0 || sy<0 ||
                                sx>=input.raster->pixels.width || sy>=input.raster->pixels.height) continue;
                            const auto at=std::size_t(sy)*input.raster->pixels.width+std::size_t(sx);
                            const auto stride=channels+unsigned(input.raster->nativeColor->alpha);
                            const auto alpha=(input.raster->nativeColor->alpha ? sample(*input.raster->nativeColor,at*stride+channels,width) : 1.)*
                                input.opacity*(input.mask.empty() ? 1. : input.mask[index]);
                            for (unsigned c=0;c<channels;++c) {
                                auto& destination=image.samples[p*channels+c];
                                destination=sample(*input.raster->nativeColor,at*stride+c,width)*alpha+destination*(1-alpha);
                            }
                        }
                    } else {
                        const auto pixel=rendered.pixels.pixels[index];const auto alpha=double(pixel>>24)/255.;
                        for (unsigned c=0;c<channels;++c)
                            image.samples[p*channels+c]=double((pixel>>(16-8*c))&255U)/255.*alpha+1-alpha;
                    }
                }
                if (multichannel && !alphaChannels) {
                    auto separated=iiColorManager::ProcessToSpotChannels{}.execute({&image,inks,length,
                        limits.maximumBytes-perFrame*std::size_t(frames)-maskBytes});
                    if (!separated) return std::unexpected(separated.error().message);
                    image=std::move(*separated);
                }
                for (std::size_t p=0;p<length;++p) for (unsigned c=0;c<channels;++c) {
                    const auto index=(first+p)*channels+c;
                    store(native.samples,index,width,image.samples[p*channels+c]);
                    image.samples[p*channels+c]=sample(native,index,width);
                }
                if (alphaChannels) {
                    for (std::size_t p=0;p<length;++p) {
                        const auto gray=std::uint32_t(std::lround(image.samples[p*channels]*255.));
                        output.pixels.pixels[first+p]=0xff000000U|gray*0x010101U;
                    }
                } else if (multichannel) {
                    iiColorManager::ColorDocument input{std::move(image),{}};
                    iiColorManager::ColorModeRequest request;request.document=std::move(input);
                    request.destinationProfile={preview.id,preview.bytes};request.destinationMode=Mode::Rgb;
                    auto displayed=iiColorManager::DocumentColorModeConverter{}.execute(request);
                    if (!displayed || displayed->image.samples.size()!=length*3)
                        return std::unexpected(displayed ? "The multichannel preview is invalid" : displayed.error().message);
                    for (std::size_t p=0;p<length;++p) {
                        const auto byte=[&](unsigned c) {return std::uint32_t(std::lround(std::clamp(displayed->image.samples[3*p+c],0.,1.)*255.));};
                        output.pixels.pixels[first+p]=0xff000000U|(byte(0)<<16)|(byte(1)<<8)|byte(2);
                    }
                } else {
                    // The preview is an explicitly color-managed derivative;
                    // the saved process samples above keep their original
                    // precision, including out-of-range floating RGB/gray.
                    const auto byteCount=length*channels*width;
                    std::vector<std::uint8_t> bytes(byteCount);
                    std::copy_n(native.samples.begin()+first*channels*width,byteCount,bytes.begin());
                    const auto nativeDepth=static_cast<iiColorManager::NativeSampleDepth>(static_cast<unsigned>(depth));
                    iiColorManager::NativeColorLayer stripe{"flatten-preview",{
                        std::uint32_t(length),1,image.mode,nativeDepth,false,std::move(bytes)}};
                    const iiColorManager::ProfileData source{working.id,working.bytes},destination{preview.id,preview.bytes};
                    using I=iiColorManager::RenderingIntent;
                    const auto intent=encoding.intent==DocumentRenderingIntent::Perceptual ? I::Perceptual :
                        encoding.intent==DocumentRenderingIntent::Saturation ? I::Saturation :
                        encoding.intent==DocumentRenderingIntent::Absolute ? I::AbsoluteColorimetric : I::RelativeColorimetric;
                    auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},image.mode,nativeDepth,
                        Mode::Rgb,iiColorManager::NativeSampleDepth::U8,&source,&destination,intent,
                        encoding.blackPointCompensation,1,length,limits.maximumBytes-perFrame*std::size_t(frames)-maskBytes,true});
                    if (!displayed || displayed->front().samples.bytes.size()!=length*3)
                        return std::unexpected(displayed ? "The flattened color preview is invalid" : displayed.error().message);
                    const auto& rgb=displayed->front().samples.bytes;
                    for (std::size_t p=0;p<length;++p)
                        output.pixels.pixels[first+p]=0xff000000U|(std::uint32_t(rgb[3*p])<<16)|
                            (std::uint32_t(rgb[3*p+1])<<8)|rgb[3*p+2];
                }
                first+=length;
            }
            native.preview=output.pixels.pixels;
            if (previous && previous->samples==native.samples && previous->preview==native.preview) continue;
            output.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));previous=output.nativeColor;
            keys.push_back(frame);assetIds.push_back(output.id);candidate.assets.emplace_back(std::move(output));
        }
        if (keys.empty()) return std::unexpected("Color flattening produced no frames");
        LayerProperties properties;properties.id=layerId;properties.name="Background";
        if (keys.size()==1) candidate.layers.emplace_back(StaticBitmapLayer{properties,StaticSource{assetIds.front()}});
        else {
            DynamicBitmapContent content;content.frameIndices=keys;
            candidate.layers.emplace_back(DynamicBitmapLayer{properties,std::move(content)});
            for (std::size_t i=0;i<keys.size();++i) candidate.frames.push_back({keys[i],{{layerId,assetIds[i]}}});
        }
        candidate.colorEncoding=encoding;candidate.formatVersion={CurrentFormatMajor,CurrentFormatMinor};
        if (!validate(candidate).ok()) return std::unexpected("The flattened document candidate is invalid");
        ColorModeConversionPlan plan;plan.sourceRevision=document.authorship.revision();plan.encoding=std::move(encoding);
        plan.flattened=std::move(candidate);plan.flattenedLayer=std::move(layerId);return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for color flattening");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<ColorModeConversionPlan,std::string> prepare_multichannel_conversion(
    const Document& document,const DocumentColorProfile& legacySrgb,const DocumentColorProfile& labProfile,
    ColorModeConversionLimits limits,std::string layerId,std::string assetPrefix)
{
    return prepare_flattened_color(document,legacySrgb,labProfile,limits,std::move(layerId),std::move(assetPrefix),true);
}

std::expected<ColorModeConversionPlan,std::string> prepare_native_flatten(
    const Document& document,ColorModeConversionLimits limits,std::string layerId,std::string assetPrefix)
{
    return prepare_flattened_color(document,{}, {},limits,std::move(layerId),std::move(assetPrefix),false);
}

std::expected<ColorModeConversionPlan,std::string> prepare_multichannel_reencoding(
    const Document& document,DocumentColorEncoding target,const DocumentColorProfile& grayProfile,
    const DocumentColorProfile& legacySrgb,ColorModeConversionLimits limits)
{
    try {
        if (!validate(document).ok() || !document.colorEncoding ||
            document.colorEncoding->model!=DocumentColorModel::Multichannel ||
            !limits.maximumAssets || !limits.maximumPixels || !limits.maximumBytes || !limits.maximumReferenceChecks)
            return std::unexpected("The source is not a valid multichannel document");
        const auto& old=*document.colorEncoding;
        const auto oldChannels=documentColorChannels(old);
        const auto inputWidth=old.depth==DocumentSampleDepth::U8 ? 1U : old.depth==DocumentSampleDepth::U16 ? 2U : 0U;
        const bool keepChannels=target.model==DocumentColorModel::Multichannel;
        if (keepChannels) {
            if (target.depth!=DocumentSampleDepth::U8 && target.depth!=DocumentSampleDepth::U16)
                return std::unexpected("Multichannel supports 8- or 16-bit samples");
            target.channels=old.channels;target.working=old.working;target.preview=old.preview;
        } else if (target.model!=DocumentColorModel::Gray && target.model!=DocumentColorModel::Rgb &&
                   target.model!=DocumentColorModel::Cmyk && target.model!=DocumentColorModel::Lab)
            return std::unexpected("Unsupported destination color mode");
        if (!inputWidth || !oldChannels || target.preview!=old.preview ||
            (target.depth==DocumentSampleDepth::F32 && target.model!=DocumentColorModel::Gray && target.model!=DocumentColorModel::Rgb))
            return std::unexpected("Invalid multichannel precision or preview profile");
        if (document.layers.size() && document.timeline.frameCount>limits.maximumReferenceChecks/document.layers.size())
            return std::unexpected("Multichannel conversion exceeds its reference-work budget");
        for (const auto& layer:document.layers) if (layerRole(layer)==LayerRole::Artwork) {
            for (FrameIndex frame=0;frame<document.timeline.frameCount;++frame) {
                const auto* asset=resolveAssetAt(document,layer,frame);
                if (!asset) continue;
                const auto* raster=std::get_if<RasterAsset>(asset);
                if (!raster || !raster->nativeColor)
                    return std::unexpected("An artwork source has no native multichannel samples");
            }
        }
        const auto outputChannels=documentColorChannels(target);
        const auto outputWidth=target.depth==DocumentSampleDepth::U8 ? 1U : target.depth==DocumentSampleDepth::U16 ? 2U :
                               target.depth==DocumentSampleDepth::F32 ? 4U : 0U;
        if (!outputChannels || !outputWidth) return std::unexpected("Invalid destination color encoding");
        std::vector<unsigned> spots;std::vector<iiColorManager::Ink> inks;
        for (unsigned c=0;c<old.channels.size();++c) if (old.channels[c].kind==DocumentChannelKind::Spot) {
            spots.push_back(c);const auto& channel=old.channels[c];
            iiColorManager::Ink ink{channel.name,channel.lab,{}};
            for (const auto& point:channel.curve) ink.curve.push_back({point.input,point.output});
            inks.push_back(std::move(ink));
        }
        using I=iiColorManager::RenderingIntent;
        const auto intent=target.intent==DocumentRenderingIntent::Perceptual ? I::Perceptual :
            target.intent==DocumentRenderingIntent::Saturation ? I::Saturation :
            target.intent==DocumentRenderingIntent::Absolute ? I::AbsoluteColorimetric : I::RelativeColorimetric;
        const auto targetMode=target.model==DocumentColorModel::Gray ? Mode::Gray :
            target.model==DocumentColorModel::Cmyk ? Mode::Cmyk :
            target.model==DocumentColorModel::Lab ? Mode::Lab : Mode::Rgb;
        const iiColorManager::ProfileData destination{target.working.id,target.working.bytes};
        const iiColorManager::ProfileData preview{target.preview.id,target.preview.bytes};
        const iiColorManager::ProfileData gray{grayProfile.id,grayProfile.bytes};
        std::size_t retained=0,totalPixels=0;
        ColorModeConversionPlan plan;plan.sourceRevision=document.authorship.revision();plan.encoding=target;
        for (const auto& asset:document.assets) {
            const auto* raster=std::get_if<RasterAsset>(&asset);
            if (!raster || !raster->nativeColor) continue;
            if (plan.rasters.size()>=limits.maximumAssets || raster->pixels.width<=0 || raster->pixels.height<=0)
                return std::unexpected("Multichannel conversion exceeds its asset budget");
            const auto count=raster->pixels.pixels.size();
            if (count>limits.maximumPixels-totalPixels) return std::unexpected("Multichannel conversion exceeds its pixel budget");
            totalPixels+=count;
            const auto inputStride=std::size_t(oldChannels+unsigned(raster->nativeColor->alpha))*inputWidth;
            const auto outputStride=std::size_t(outputChannels+unsigned(raster->nativeColor->alpha))*outputWidth;
            if (count>std::numeric_limits<std::size_t>::max()/inputStride ||
                raster->nativeColor->samples.size()!=count*inputStride ||
                count>std::numeric_limits<std::size_t>::max()/(outputStride+8))
                return std::unexpected("Invalid multichannel raster storage");
            const auto bytes=count*(outputStride+8);
            if (retained>limits.maximumBytes || bytes>limits.maximumBytes-retained)
                return std::unexpected("Multichannel conversion exceeds its memory budget");
            retained+=bytes;
            RasterAsset result;result.id=raster->id;result.pixels.width=raster->pixels.width;result.pixels.height=raster->pixels.height;
            result.pixels.pixels.resize(count);
            NativeRasterColor native;native.alpha=raster->nativeColor->alpha;native.samples.resize(count*outputStride);
            constexpr std::size_t stripeLimit=4096;
            for (std::size_t first=0;first<count;) {
                const auto length=std::min(stripeLimit,count-first);
                const auto scratchPerPixel=(std::size_t(oldChannels)+outputChannels+16)*sizeof(double)*4;
                if (length>(limits.maximumBytes-retained)/scratchPerPixel)
                    return std::unexpected("Multichannel conversion exceeds its temporary memory budget");
                if (keepChannels) {
                    for (std::size_t p=0;p<length;++p) for (unsigned c=0;c<oldChannels+unsigned(native.alpha);++c) {
                        const auto value=sample(*raster->nativeColor,(first+p)*(oldChannels+unsigned(native.alpha))+c,inputWidth);
                        store(native.samples,(first+p)*(oldChannels+unsigned(native.alpha))+c,outputWidth,value);
                    }
                }
                const auto& source=keepChannels ? native : *raster->nativeColor;
                const auto sourceWidth=keepChannels ? outputWidth : inputWidth;
                iiColorManager::ColorImage image;image.width=std::uint32_t(length);image.height=1;
                image.mode=spots.empty() ? Mode::Gray : Mode::Multichannel;
                image.channels=spots.empty() ? 1U : static_cast<unsigned>(spots.size());image.inks=inks;
                image.samples.resize(length*image.channels);
                if (native.alpha) image.alpha.resize(length);
                for (std::size_t p=0;p<length;++p) {
                    const auto base=(first+p)*(oldChannels+unsigned(native.alpha));
                    if (spots.empty()) image.samples[p]=sample(source,base,sourceWidth);
                    else for (std::size_t c=0;c<spots.size();++c)
                        image.samples[p*spots.size()+c]=sample(source,base+spots[c],sourceWidth);
                    if (native.alpha) image.alpha[p]=sample(source,base+oldChannels,sourceWidth);
                }
                if (keepChannels && spots.empty()) {
                    for (std::size_t p=0;p<length;++p) {
                        const auto grayByte=std::uint32_t(std::lround(image.samples[p]*255.));
                        const auto alpha=native.alpha ? std::uint32_t(std::lround(image.alpha[p]*255.)) : 255U;
                        result.pixels.pixels[first+p]=(alpha<<24)|grayByte*0x010101U;
                    }
                } else {
                    iiColorManager::ColorModeRequest request;
                    request.document.image=std::move(image);
                    if (spots.empty()) {request.sourceProfile=gray;request.document.policy.profileId=gray.id;}
                    request.document.policy.intent=intent;
                    request.document.policy.blackPointCompensation=target.blackPointCompensation;
                    request.destinationProfile=keepChannels ? preview : destination;
                    request.destinationMode=keepChannels ? Mode::Rgb : targetMode;
                    auto converted=iiColorManager::DocumentColorModeConverter{}.execute(request);
                    if (!converted) return std::unexpected(converted.error().message);
                    if (keepChannels) {
                        if (converted->image.samples.size()!=length*3) return std::unexpected("Invalid spot preview");
                        for (std::size_t p=0;p<length;++p) {
                            const auto byte=[&](unsigned c) {return std::uint32_t(std::lround(std::clamp(converted->image.samples[3*p+c],0.,1.)*255.));};
                            const auto alpha=native.alpha ? std::uint32_t(std::lround(converted->image.alpha[p]*255.)) : 255U;
                            result.pixels.pixels[first+p]=(alpha<<24)|(byte(0)<<16)|(byte(1)<<8)|byte(2);
                        }
                    } else {
                        auto encoded=iiColorManager::NativeColorSampleCodec{}.execute({iiColorManager::NativeSampleAction::Encode,
                            nullptr,&converted->image,static_cast<iiColorManager::NativeSampleDepth>(static_cast<unsigned>(target.depth)),native.alpha,
                            length,limits.maximumBytes-retained});
                        if (!encoded || !encoded->native || encoded->native->bytes.size()!=length*outputStride)
                            return std::unexpected(encoded ? "Invalid converted process channels" : encoded.error().message);
                        std::copy(encoded->native->bytes.begin(),encoded->native->bytes.end(),native.samples.begin()+first*outputStride);
                        iiColorManager::NativeColorLayer stripe{"spot-conversion",std::move(*encoded->native)};
                        auto displayed=iiColorManager::convertNativeLayers({std::span{&stripe,1},targetMode,
                            static_cast<iiColorManager::NativeSampleDepth>(static_cast<unsigned>(target.depth)),Mode::Rgb,iiColorManager::NativeSampleDepth::U8,
                            &destination,&preview,intent,target.blackPointCompensation,1,length,limits.maximumBytes-retained,true});
                        if (!displayed) return std::unexpected(displayed.error().message);
                        const auto& pixels=displayed->front().samples.bytes;const auto stride=native.alpha ? 4U : 3U;
                        if (pixels.size()!=length*stride) return std::unexpected("Invalid process color preview");
                        for (std::size_t p=0;p<length;++p) {
                            const auto at=p*stride;const auto alpha=native.alpha ? std::uint32_t(pixels[at+3]) : 255U;
                            result.pixels.pixels[first+p]=(alpha<<24)|(std::uint32_t(pixels[at])<<16)|
                                (std::uint32_t(pixels[at+1])<<8)|pixels[at+2];
                        }
                    }
                }
                first+=length;
            }
            native.preview=result.pixels.pixels;
            result.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));
            plan.rasters.push_back(std::move(result));
        }
        if (plan.rasters.empty()) return std::unexpected("The multichannel document has no native raster");
        if (!keepChannels && target.model==DocumentColorModel::Rgb && target.depth==DocumentSampleDepth::U8 &&
            target.working==legacySrgb && target.preview==legacySrgb) {
            for (auto& raster:plan.rasters) raster.nativeColor.reset();
            plan.encoding.reset();
        }
        return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for multichannel conversion");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

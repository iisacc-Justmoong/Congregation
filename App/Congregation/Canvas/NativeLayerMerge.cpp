#include "ColorModeConversion.h"

#include <Document/CanvasSampling.h>

#include <iiColorManager/NativeLayerConversion.h>
#include <Render/FrameRenderer.h>
#include <Validation/Validation.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Native samples are borrowed only during this synchronous operation. The
// document validator has already checked their layout and floating values.
double read_sample(const NativeRasterColor& value,std::size_t index,unsigned width)
{
    std::uint32_t bits=0;
    for (unsigned b=0;b<width;++b) bits|=std::uint32_t(value.samples[index*width+b])<<(8*b);
    return width==1 ? double(bits)/255. : width==2 ? double(bits)/65535. : double(std::bit_cast<float>(bits));
}
bool write_sample(std::vector<std::uint8_t>& bytes,std::size_t index,unsigned width,double value)
{
    if (!std::isfinite(value) || (width==4 && std::abs(value)>std::numeric_limits<float>::max())) return false;
    const auto bits=width==4 ? std::bit_cast<std::uint32_t>(static_cast<float>(value)) :
        std::uint32_t(std::lround(std::clamp(value,0.,1.)*(width==1 ? 255. : 65535.)));
    for (unsigned b=0;b<width;++b) bytes[index*width+b]=std::uint8_t(bits>>(8*b));
    return true;
}
}

// Merge a caller-selected, bounded region in the document's working channels.
// The returned candidate owns its new assets. Unsupported compositing or a
// stale/locked source fails before publication; history and I/O stay with the
// caller. A selected merge retains its group, while a visible-stack merge keeps
// hidden layers and their relationships intact.
std::expected<ColorModeConversionPlan,std::string> prepare_native_layer_merge(
    const Document& document,std::span<const std::string> selected,CanvasRegion region,
    ColorModeConversionLimits limits,std::string layerId,std::string assetPrefix,bool visibleStack)
{
    try {
        if (!validate(document).ok() || !document.colorEncoding || document.canvasMode!=CanvasMode::Finite ||
            !document.artboards.empty() || selected.empty() || layerId.empty() || assetPrefix.empty() ||
            findLayer(document,layerId) || region.extent.width<=0 || region.extent.height<=0 ||
            std::int64_t(region.origin.x)+region.extent.width>std::numeric_limits<std::int32_t>::max() ||
            std::int64_t(region.origin.y)+region.extent.height>std::numeric_limits<std::int32_t>::max() ||
            !limits.maximumAssets || !limits.maximumPixels || !limits.maximumBytes || !limits.maximumReferenceChecks)
            return std::unexpected("Native merge requires a valid bounded document and region");
        const auto& encoding=*document.colorEncoding;
        using Mode=iiColorManager::DocumentColorMode;
        const auto mode=encoding.model==DocumentColorModel::Gray ? std::optional{Mode::Gray} :
            encoding.model==DocumentColorModel::Rgb ? std::optional{Mode::Rgb} :
            encoding.model==DocumentColorModel::Cmyk ? std::optional{Mode::Cmyk} :
            encoding.model==DocumentColorModel::Lab ? std::optional{Mode::Lab} : std::nullopt;
        const auto channels=documentColorChannels(encoding);
        const auto width=encoding.depth==DocumentSampleDepth::U8 ? 1U :
            encoding.depth==DocumentSampleDepth::U16 ? 2U : encoding.depth==DocumentSampleDepth::F32 ? 4U : 0U;
        const auto count=std::uint64_t(region.extent.width)*std::uint64_t(region.extent.height);
        const auto frames=std::uint64_t(document.timeline.frameCount);
        if (!mode || !channels || !width || !frames || count>limits.maximumPixels ||
            frames>limits.maximumPixels/count || frames>limits.maximumAssets ||
            selected.size()>limits.maximumReferenceChecks/count/frames)
            return std::unexpected("Native merge exceeds its color or work limits");
        const auto stride=std::size_t(channels+1)*width;
        if (count>std::numeric_limits<std::size_t>::max()/(stride+8) ||
            std::size_t(count)*(stride+8)>limits.maximumBytes/frames)
            return std::unexpected("Native merge exceeds its memory limit");
        const auto reserved=std::size_t(count)*(stride+8)*std::size_t(frames);
        std::unordered_set<std::string_view> wanted;
        for (const auto& id:selected) if (id.empty() || !wanted.insert(id).second)
            return std::unexpected("Native merge layer identities must be distinct");
        std::size_t first=document.layers.size(),last=0,found=0;
        std::string parent;
        for (std::size_t i=0;i<document.layers.size();++i) {
            const auto& layer=document.layers[i];const auto& p=layerProperties(layer);
            auto owner=document.relations.groups.groupOf(p.id);
            bool visible=p.visible;auto ancestor=owner;std::size_t nesting=0;
            while (!ancestor.empty()) {
                if (++nesting>document.relations.groups.groups().size()) return std::unexpected("Invalid layer group nesting");
                const auto* group=document.relations.groups.find(ancestor);
                if (!group) return std::unexpected("Layer group is unavailable");
                visible=visible && group->visible;
                if (visibleStack && ((group->mask && group->mask->enabled) ||
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
                    (group->vectorMask && group->vectorMask->enabled) ||
#endif
                    group->appearance!=LayerGroupAppearance{}))
                    return std::unexpected("Visible native merge requires a native-precision group compositor");
                ancestor=group->parentId;
            }
            const bool include=wanted.contains(p.id);
            if (visibleStack && layerRole(layer)==LayerRole::Artwork && visible!=include)
                return std::unexpected("Visible native merge selection changed");
            if (!include && p.appearance.clippedToBelow)
                return std::unexpected("Native merge cannot change an existing clipping chain");
            if (!include) continue;
            if (!visible || layerRole(layer)!=LayerRole::Artwork ||
                (!std::holds_alternative<StaticBitmapLayer>(layer) && !std::holds_alternative<DynamicBitmapLayer>(layer)) ||
                hasLayerLock(document.relations.locks.effective(document,p.id),LayerLock::Structure))
                return std::unexpected("Native merge requires visible unlocked raster layers");
            auto unsupported=p.appearance;unsupported.rasterMask.reset();unsupported.fillOpacity=1;
            if (p.blendMode!=RasterBlendMode::SourceOver || unsupported!=LayerAppearance{})
                return std::unexpected("The selected appearance needs a native-precision compositor");
            if (!visibleStack) {
                if (!found) parent=owner;
                else if (parent!=owner) return std::unexpected("Native merge layers must share a group");
            }
            first=std::min(first,i);last=i;++found;
        }
        if (found!=selected.size()) return std::unexpected("A native merge layer was not found");
        if (!visibleStack) for (std::size_t i=first;i<=last;++i) {
            const auto& p=layerProperties(document.layers[i]);
            if (!wanted.contains(p.id) && p.visible) return std::unexpected("Native merge would reorder an intervening layer");
        }
        if (!color_reference_work_within(document,limits.maximumReferenceChecks,2))
            return std::unexpected("Native merge exceeds its reference-work limit");
        auto candidate=document;
        for (const auto& id:selected) candidate.relations.removeLayer(id);
        std::size_t insertAt=0;
        for (std::size_t i=0;i<first;++i) if (!wanted.contains(layerProperties(document.layers[i]).id)) ++insertAt;
        std::erase_if(candidate.layers,[&](const Layer& layer){return wanted.contains(layerProperties(layer).id);});
        for (auto& frame:candidate.frames)
            std::erase_if(frame.keyframes,[&](const Keyframe& key){return wanted.contains(key.layerId);});
        std::erase_if(candidate.frames,[](const Frame& frame){return frame.keyframes.empty();});
        // Appending protects surviving group contiguity. Without groups, the
        // original bottom visible position also preserves hidden-layer order
        // relative to the merged result when those layers are shown later.
        if (visibleStack && !document.relations.groups.groups().empty()) insertAt=candidate.layers.size();
        for (auto it=candidate.assets.begin();it!=candidate.assets.end();) {
            const auto* raster=std::get_if<RasterAsset>(&*it);
            if (raster && raster->nativeColor && assetReferences(candidate,raster->id).empty() &&
                !assetReferences(document,raster->id).empty()) it=candidate.assets.erase(it);
            else ++it;
        }
        const iiColorManager::ProfileData working{encoding.working.id,encoding.working.bytes};
        const iiColorManager::ProfileData preview{encoding.preview.id,encoding.preview.bytes};
        using I=iiColorManager::RenderingIntent;
        const auto intent=encoding.intent==DocumentRenderingIntent::Perceptual ? I::Perceptual :
            encoding.intent==DocumentRenderingIntent::Saturation ? I::Saturation :
            encoding.intent==DocumentRenderingIntent::Absolute ? I::AbsoluteColorimetric : I::RelativeColorimetric;
        const auto depth=static_cast<iiColorManager::NativeSampleDepth>(static_cast<unsigned>(encoding.depth));
        struct Input final {const RasterAsset* raster;AffineTransform inverse;double opacity;std::vector<double> mask;};
        std::vector<FrameIndex> keys;std::vector<std::string> assets;
        std::shared_ptr<const NativeRasterColor> previous;
        std::uint64_t maskWork=0;
        for (FrameIndex frame=0;frame<document.timeline.frameCount;++frame) {
            std::vector<Input> inputs;inputs.reserve(selected.size());std::size_t maskBytes=0;
            for (const auto& layer:document.layers) {
                const auto& p=layerProperties(layer);if (!wanted.contains(p.id)) continue;
                const auto sampled=sampleLayerAt(document,layer,frame);if (!sampled.visible || sampled.opacity==0) continue;
                const auto* asset=resolveAssetAt(document,layer,frame);if (!asset) continue;
                const auto* raster=std::get_if<RasterAsset>(asset);
                if (!raster || !raster->nativeColor || raster->scene3D)
                    return std::unexpected("A selected frame has no native raster channels");
                const auto& t=sampled.transform;const auto determinant=t.m11*t.m22-t.m12*t.m21;
                if (!std::isfinite(determinant) || determinant==0) return std::unexpected("A layer transform is invalid");
                AffineTransform inverse{t.m22/determinant,-t.m12/determinant,-t.m21/determinant,t.m11/determinant,0,0};
                inverse.translationX=-(inverse.m11*t.translationX+inverse.m21*t.translationY);
                inverse.translationY=-(inverse.m12*t.translationX+inverse.m22*t.translationY);
                if (!std::isfinite(inverse.m11) || !std::isfinite(inverse.m12) || !std::isfinite(inverse.m21) ||
                    !std::isfinite(inverse.m22) || !std::isfinite(inverse.translationX) || !std::isfinite(inverse.translationY))
                    return std::unexpected("A layer transform exceeds the finite range");
                Input input{raster,inverse,sampled.opacity*p.appearance.fillOpacity,{}};
                if (p.appearance.rasterMask && p.appearance.rasterMask->enabled) {
                    const auto spare=limits.maximumBytes-reserved;
                    if (count>std::numeric_limits<std::size_t>::max()/sizeof(double) || maskBytes>spare ||
                        count*sizeof(double)>spare-maskBytes || maskWork>=limits.maximumReferenceChecks)
                        return std::unexpected("Native merge masks exceed the working budget");
                    auto mask=renderRasterMaskCoverageRegion(document,p.id,frame,region,std::size_t(count),
                                                             limits.maximumReferenceChecks-maskWork);
                    if (!mask.ok() || mask.coverage.size()!=count)
                        return std::unexpected(mask.message.empty() ? "Cannot evaluate a merge mask" : mask.message);
                    maskWork+=mask.workUnits;maskBytes+=std::size_t(count)*sizeof(double);input.mask=std::move(mask.coverage);
                }
                inputs.push_back(std::move(input));
            }
            RasterAsset output;output.id=assetPrefix+":"+std::to_string(frame);
            if (findAsset(document,output.id) || findAudioAsset(document,output.id)) return std::unexpected("Merge asset ID already exists");
            output.pixels.width=region.extent.width;output.pixels.height=region.extent.height;
            output.pixels.pixels.resize(std::size_t(count));
            NativeRasterColor native;native.alpha=true;native.samples.resize(std::size_t(count)*stride);
            for (std::size_t i=0;i<count;++i) {
                const double x=double(region.origin.x)+double(i%std::size_t(region.extent.width))+.5;
                const double y=double(region.origin.y)+double(i/std::size_t(region.extent.width))+.5;
                double values[4]{},alpha=0;
                for (const auto& input:inputs) {
                    const auto& t=input.inverse;const auto sx=t.m11*x+t.m21*y+t.translationX,sy=t.m12*x+t.m22*y+t.translationY;
                    if (!std::isfinite(sx) || !std::isfinite(sy) || sx<0 || sy<0 ||
                        sx>=input.raster->pixels.width || sy>=input.raster->pixels.height) continue;
                    const auto at=std::size_t(sy)*input.raster->pixels.width+std::size_t(sx);
                    const auto oldStride=channels+unsigned(input.raster->nativeColor->alpha);
                    const auto sourceAlpha=(input.raster->nativeColor->alpha ? read_sample(*input.raster->nativeColor,at*oldStride+channels,width) : 1.)*
                        input.opacity*(input.mask.empty() ? 1. : input.mask[i]);
                    const auto next=std::clamp(sourceAlpha+alpha*(1-sourceAlpha),0.,1.);
                    if (next>0) for (unsigned c=0;c<channels;++c)
                        values[c]=(read_sample(*input.raster->nativeColor,at*oldStride+c,width)*sourceAlpha+
                                   values[c]*alpha*(1-sourceAlpha))/next;
                    alpha=next;
                }
                for (unsigned c=0;c<channels;++c) if (!write_sample(native.samples,i*(channels+1)+c,width,values[c]))
                    return std::unexpected("A merged native channel exceeds its numeric range");
                if (!write_sample(native.samples,i*(channels+1)+channels,width,alpha))
                    return std::unexpected("A merged alpha channel is invalid");
            }
            constexpr std::size_t stripeLimit=2048;
            for (std::size_t start=0;start<count;) {
                const auto length=std::min(stripeLimit,std::size_t(count)-start),bytes=length*stride;
                std::vector<std::uint8_t> slice(bytes);
                std::copy_n(native.samples.begin()+start*stride,bytes,slice.begin());
                iiColorManager::NativeColorLayer stripe{"merge-preview",{std::uint32_t(length),1,*mode,depth,true,std::move(slice)}};
                auto converted=iiColorManager::convertNativeLayers({std::span{&stripe,1},*mode,depth,Mode::Rgb,
                    iiColorManager::NativeSampleDepth::U8,&working,&preview,intent,encoding.blackPointCompensation,
                    1,length,limits.maximumBytes-reserved-maskBytes,true});
                if (!converted || converted->front().samples.bytes.size()!=length*4)
                    return std::unexpected(converted ? "The merged preview is invalid" : converted.error().message);
                const auto& rgba=converted->front().samples.bytes;
                for (std::size_t p=0;p<length;++p) output.pixels.pixels[start+p]=(std::uint32_t(rgba[4*p+3])<<24)|
                    (std::uint32_t(rgba[4*p])<<16)|(std::uint32_t(rgba[4*p+1])<<8)|rgba[4*p+2];
                start+=length;
            }
            native.preview=output.pixels.pixels;
            if (previous && previous->samples==native.samples && previous->preview==native.preview) continue;
            output.nativeColor=std::make_shared<const NativeRasterColor>(std::move(native));previous=output.nativeColor;
            keys.push_back(frame);assets.push_back(output.id);candidate.assets.emplace_back(std::move(output));
        }
        if (keys.empty()) return std::unexpected("Native merge produced no frame");
        LayerProperties properties;properties.id=layerId;properties.name=layerProperties(*findLayer(document,selected.front())).name;
        properties.transform.translationX=region.origin.x;properties.transform.translationY=region.origin.y;
        Layer replacement;
        if (keys.size()==1) replacement=StaticBitmapLayer{properties,StaticSource{assets.front()}};
        else {
            DynamicBitmapContent content;content.frameIndices=keys;replacement=DynamicBitmapLayer{properties,std::move(content)};
            for (std::size_t i=0;i<keys.size();++i) {
                auto at=std::lower_bound(candidate.frames.begin(),candidate.frames.end(),keys[i],
                    [](const Frame& value,FrameIndex key){return value.index<key;});
                if (at==candidate.frames.end() || at->index!=keys[i]) at=candidate.frames.insert(at,Frame{keys[i],{}});
                auto key=std::lower_bound(at->keyframes.begin(),at->keyframes.end(),layerId,
                    [](const Keyframe& value,const std::string& id){return value.layerId<id;});
                at->keyframes.insert(key,{layerId,assets[i]});
            }
        }
        candidate.layers.insert(candidate.layers.begin()+static_cast<std::ptrdiff_t>(insertAt),std::move(replacement));
        if (!parent.empty() && !candidate.relations.groups.assign(layerId,parent)) return std::unexpected("Cannot preserve the merge group");
        candidate.formatVersion={CurrentFormatMajor,CurrentFormatMinor};
        if (!validate(candidate).ok()) return std::unexpected("The native merge candidate is invalid");
        ColorModeConversionPlan plan;plan.sourceRevision=document.authorship.revision();plan.encoding=encoding;
        plan.flattened=std::move(candidate);plan.flattenedLayer=std::move(layerId);return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for native layer merge");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

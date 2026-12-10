#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <Shared/Data.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <ranges>
#include <string>
#include <vector>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// All frame values are detached from the source. The owner thread publishes
// them together, and the old mask remains valid until that publication.
struct MaskedFrame final {
    FrameIndex frame=0;
    ::RasterLayer pixels;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    std::shared_ptr<const NativeRasterColor> color;
#endif
};
}

bool Artwork::apply_layer_mask()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (selected_nodes_include_group()) return fail("Applying a group mask is not available");
    if (selected_layers().size()!=1) return fail("Select one layer before applying a mask");
    if (stroke_active()) return fail("Finish the current stroke before applying a mask");
    const auto* item=findLayer(draft_,selected_);
    if (!item || (!std::holds_alternative<StaticBitmapLayer>(*item) &&
                  !std::holds_alternative<DynamicBitmapLayer>(*item)
#if CONGREGATION_LAYER_SLICE_API
                  && !std::holds_alternative<VideoLayer>(*item)
#endif
                  ))
        return fail("Applying a mask requires a bitmap layer");
    const auto properties=layerProperties(*item);
    if (!properties.appearance.rasterMask) return fail("The selected layer has no raster mask");
    const auto mask=*properties.appearance.rasterMask;
    const auto locks=draft_.relations.locks.effective(draft_,properties.id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected layer is locked");
    if (std::ranges::any_of(properties.appearance.filters,[](const auto& filter){return filter.enabled;}))
        return fail("This layer requires filter-aware mask application");
    if (!findRasterAsset(draft_,mask.assetId)) return fail("The layer mask is unavailable");
#if CONGREGATION_LAYER_SLICE_API
    const bool videoTarget=std::holds_alternative<VideoLayer>(*item);
#endif

    // A linked mask stays in the same source-pixel coordinates throughout
    // motion. A stationary unlinked mask can also be applied once to a static
    // source. Otherwise preserve animation by preparing each affected frame.
    const bool single=std::holds_alternative<StaticBitmapLayer>(*item) &&
                      (mask.linkedToLayer || properties.motion.empty() || draft_.timeline.frameCount==1);
    const auto first=properties.frameRange ? properties.frameRange->firstFrame : FrameIndex{0};
    const auto last=properties.frameRange ? properties.frameRange->lastFrame : FrameIndex(draft_.timeline.frameCount-1);
    if (first>last || last>=draft_.timeline.frameCount) return fail("The layer frame range is invalid");
    const auto maxWork=history_budget_>std::numeric_limits<std::uint64_t>::max()/16 ?
        std::numeric_limits<std::uint64_t>::max() : std::uint64_t(history_budget_)*16;
    std::uint64_t work=0,pixelsTotal=0;
    std::size_t retained=0;
    try {
        std::vector<MaskedFrame> frames;
        const auto requested=single ? std::uint64_t{1} : std::uint64_t(last)-first+1;
        if (requested>history_budget_/sizeof(MaskedFrame)) return fail("Mask application exceeds the frame budget");
        frames.reserve(std::size_t(requested));
        for (FrameIndex frame=first;;++frame) {
            const auto* asset=resolveAssetAt(draft_,*item,frame);
#if CONGREGATION_LAYER_SLICE_API
            const auto* video=std::get_if<VideoLayer>(item);
            const auto* bitmap=video ? videoFrameOverrideAt(draft_,*video,frame) :
                asset ? std::get_if<RasterAsset>(asset) : nullptr;
            const auto* sourcePixels=video ? resolveVideoFrameAt(draft_,*video,frame) : bitmap ? &bitmap->pixels : nullptr;
#else
            const auto* bitmap=asset ? std::get_if<RasterAsset>(asset) : nullptr;
            const auto* sourcePixels=bitmap ? &bitmap->pixels : nullptr;
#endif
            if (asset && !sourcePixels) {
#if CONGREGATION_LAYER_SLICE_API
                if (!video)
#endif
                    return fail("The mask source must be an ordinary finite raster");
            }
            if (bitmap && bitmap->scene3D) return fail("Rasterize the 3D layer before applying a mask");
            if (sourcePixels) {
                const auto& source=*sourcePixels;
                if (source.width<=0 || source.height<=0) return fail("The mask source raster is invalid");
                const auto count=std::uint64_t(source.width)*std::uint64_t(source.height);
                if (count!=source.pixels.size() || count>64ULL*1024*1024-pixelsTotal || count>history_budget_/16)
                    return fail("Applying the mask exceeds the pixel budget");
                pixelsTotal+=count;
                if (!maxWork || count>maxWork-work)
                    return fail("Applying the mask exceeds the feather-work budget");
                const auto previewBytes=std::size_t(count)*sizeof(std::uint32_t);
                std::size_t frameBytes=previewBytes;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (bitmap && bitmap->nativeColor) {
                    if (!draft_.colorEncoding) return fail("The native mask source has no color encoding");
                    const auto& encoding=*draft_.colorEncoding;
                    const auto width=encoding.depth==DocumentSampleDepth::U8 ? 1U :
                        encoding.depth==DocumentSampleDepth::U16 ? 2U : 4U;
                    const auto channels=documentColorChannels(encoding);
                    const auto stride=std::size_t(channels+1)*width;
                    if (count>std::numeric_limits<std::size_t>::max()/stride)
                        return fail("Applying the native mask exceeds the working budget");
                    const auto sampleBytes=std::size_t(count)*stride;
                    if (sampleBytes>history_budget_ || frameBytes>history_budget_-sampleBytes)
                        return fail("Applying the native mask exceeds the working budget");
                    frameBytes+=sampleBytes;
                    if (frameBytes>history_budget_-previewBytes) return fail("Applying the native mask exceeds the working budget");
                    frameBytes+=previewBytes;
                }
#endif
                if (retained>history_budget_ || frameBytes>history_budget_-retained)
                    return fail("Applying the mask exceeds the retained history budget");
                auto rendered=renderRasterMaskCoverage(draft_,selected_,frame,std::size_t(count),maxWork-work);
                if (!rendered.ok() || rendered.coverage.size()!=count)
                    return fail(rendered.message.empty() ? "Cannot evaluate the layer mask" : rendered.message);
                work+=rendered.workUnits;
                const auto coverageBytes=rendered.coverage.size()*sizeof(double);
                if (coverageBytes>=history_budget_-retained ||
                    frameBytes>history_budget_-retained-coverageBytes)
                    return fail("Applying the mask exceeds the working budget");
                MaskedFrame prepared;prepared.frame=frame;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (bitmap && bitmap->nativeColor) {
                    auto native=prepare_native_alpha_mask(*draft_.colorEncoding,*bitmap,bitmap->id,rendered.coverage,
                                                          history_budget_-retained-coverageBytes);
                    if (!native) return fail(native.error());
                    prepared.pixels=std::move(native->pixels);prepared.color=std::move(native->nativeColor);
                } else
#endif
                {
                    prepared.pixels=source;
                    for (std::size_t i=0;i<rendered.coverage.size();++i) {
                        auto& pixel=prepared.pixels.pixels[i];
                        const auto alpha=std::uint32_t(std::lround((pixel>>24)*rendered.coverage[i]));
                        pixel=(pixel&0x00ffffffU)|(alpha<<24);
                    }
                }
                retained+=frameBytes;frames.push_back(std::move(prepared));
            }
            if (single || frame==last) break;
        }
        if (frames.empty()) return fail("The selected layer has no bitmap frames");
        const auto key=selected_,oldMask=mask.assetId;
        auto appearance=properties.appearance;appearance.rasterMask.reset();
        return edit([&](DocumentEditor& editor) {
            if (single) {
                const auto* current=findLayer(draft_,key);
                const auto* source=current ? staticLayerSource(*current) : nullptr;
                if (!source) return false;
                const auto previous=source->assetId,replacement=uuid();
                if (!editor.insertRasterAsset(replacement,std::move(frames.front().pixels)).ok()) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (frames.front().color) {
                    auto* inserted=findRasterAsset(draft_,replacement);
                    if (!inserted) return false;
                    inserted->nativeColor=std::move(frames.front().color);
                }
#endif
                if (!editor.setStaticSource(key,replacement).ok()) return false;
                if (previous!=oldMask && findAsset(draft_,previous) && assetReferences(draft_,previous).empty() &&
                    !editor.removeAsset(previous).ok()) return false;
            } else {
                for (auto& prepared:frames) {
                    std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
                    if (videoTarget) {
                        if (!replace_video_frame_bitmap(editor,prepared.frame,std::move(prepared.pixels),replacement
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                                       ,std::move(prepared.color)
#endif
                                                       )) return false;
                        continue;
                    }
#endif
                    if (!replace_frame_bitmap(editor,prepared.frame,std::move(prepared.pixels),replacement
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                              ,std::move(prepared.color)
#endif
                                              )) return false;
                }
            }
            if (!editor.setLayerAppearance(key,std::move(appearance)).ok()) return false;
            return !findAsset(draft_,oldMask) || !assetReferences(draft_,oldMask).empty() || editor.removeAsset(oldMask).ok();
        },{DocumentChangeKind::properties,key});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to apply the layer mask");
    }
}
} // namespace congregation::native

#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#include <bit>
#endif
#include <iiFileProvider>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <ranges>
#include <string>

namespace congregation::native {
using namespace iiSharedCanvas;

// Transfer source alpha to a linked mask and replace the bitmap using detached
// values. The caller owns the working session and serializes the operation;
// the document editor publishes both assets and the layer change atomically.
bool Artwork::create_mask_from_transparency()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (selected_nodes_include_group()) return fail("Transparency conversion requires an individual layer");
    if (selected_layers().size() != 1) return fail("Select one layer before creating a mask");
    if (stroke_active()) return fail("Finish the current stroke before creating a mask");
    const auto* item = findLayer(draft_, selected_);
    if (!item || !std::holds_alternative<StaticBitmapLayer>(*item))
        return fail("Transparency conversion currently requires a static bitmap layer");
    const auto& properties = layerProperties(*item);
    if (properties.appearance.rasterMask) return fail("The selected layer already has a raster mask");
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    if (std::ranges::any_of(properties.appearance.filters, [](const auto& filter) { return filter.enabled; }))
        return fail("Layer filters require filter-aware transparency conversion");
    const auto* source = staticLayerSource(*item);
    const auto* bitmap = source ? findRasterAsset(draft_, source->assetId) : nullptr;
    if (!bitmap || bitmap->pixels.width <= 0 || bitmap->pixels.height <= 0)
        return fail("The selected layer has no finite bitmap");
    const auto count = std::uint64_t(bitmap->pixels.width) * std::uint64_t(bitmap->pixels.height);
    if (count != bitmap->pixels.pixels.size()) return fail("Invalid bitmap storage");
    if (count > 64ULL * 1024 * 1024 || count > history_budget_ / 12)
        return fail("Transparency conversion exceeds the working or undo budget");
    try {
        auto content = bitmap->pixels;
        auto mask_pixels = makeRasterLayer(content.width, content.height, 0xff000000U);
        for (std::size_t index = 0; index < content.pixels.size(); ++index) {
            const auto alpha = content.pixels[index] >> 24;
            content.pixels[index] |= 0xff000000U;
            mask_pixels.pixels[index] = 0xff000000U | (alpha << 16) | (alpha << 8) | alpha;
        }
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session_identity = iiFileProvider::native::sha256(path_text(recovery_));
        std::string content_id, mask_id;
        for (std::size_t index = 1; index <= 65536; ++index) {
            const auto prefix = std::string("mask-transparency-") + session_identity + "-" +
                                std::to_string(file_.revision()) + "-" + std::to_string(index);
            auto new_content = prefix + "-content", new_mask = prefix + "-mask";
            if (!findAsset(draft_, new_content) && !findAudioAsset(draft_, new_content) &&
                !findAsset(draft_, new_mask) && !findAudioAsset(draft_, new_mask)) {
                content_id = std::move(new_content); mask_id = std::move(new_mask); break;
            }
        }
        if (content_id.empty()) return fail("Cannot allocate unique bitmap identities");
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        std::shared_ptr<const NativeRasterColor> nativeColor;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        std::shared_ptr<const NativeMaskCoverage> nativeMask;
#endif
        if (bitmap->nativeColor) {
            if (!draft_.colorEncoding) return fail("The native transparency source has no working color encoding");
            const auto& encoding=*draft_.colorEncoding;
            const auto channels=documentColorChannels(encoding);
            const auto bytes=encoding.depth==DocumentSampleDepth::U8 ? 1U :
                encoding.depth==DocumentSampleDepth::U16 ? 2U : 4U;
            const auto stride=std::size_t(channels+unsigned(bitmap->nativeColor->alpha))*bytes;
            if (count>std::numeric_limits<std::size_t>::max()/stride ||
                bitmap->nativeColor->samples.size()!=std::size_t(count)*stride)
                return fail("The native transparency source is invalid");
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            if (bitmap->nativeColor->alpha && bytes>1) {
                if (count>history_budget_/(bytes+sizeof(std::uint32_t)))
                    return fail("The native mask exceeds the working budget");
                NativeMaskCoverage mask;mask.depth=encoding.depth;
                mask.samples.resize(std::size_t(count)*bytes);mask.preview=mask_pixels.pixels;
                for (std::size_t i=0;i<std::size_t(count);++i)
                    std::copy_n(bitmap->nativeColor->samples.data()+i*stride+std::size_t(channels)*bytes,
                                bytes,mask.samples.data()+i*bytes);
                nativeMask=std::make_shared<const NativeMaskCoverage>(std::move(mask));
            }
#else
            if (bitmap->nativeColor->alpha) for (std::size_t i=0;i<std::size_t(count);++i) {
                const auto* sample=bitmap->nativeColor->samples.data()+i*stride+std::size_t(channels)*bytes;
                std::uint32_t bits=0;for (unsigned j=0;j<bytes;++j) bits|=std::uint32_t(sample[j])<<(8*j);
                const auto displayed=bitmap->pixels.pixels[i]>>24;
                const bool exact=bytes==1 ? bits==displayed : bytes==2 ? bits==displayed*257U :
                    std::bit_cast<float>(bits)==float(displayed)/255.0F;
                if (!exact) return fail("This transparency needs a high-precision layer mask");
            }
#endif
            // A 16-bit or float alpha just below one can already display as
            // 255. Set the native alpha itself to one, even when its preview
            // byte did not change; otherwise the transferred mask would apply
            // that original alpha a second time. Color samples stay exact.
            const auto retainedPerPixel=stride+3*sizeof(std::uint32_t)+
                (bitmap->nativeColor->alpha && bytes>1 ? bytes+sizeof(std::uint32_t) : 0U);
            if (!retainedPerPixel || count>history_budget_/retainedPerPixel)
                return fail("Transparency conversion exceeds the working budget");
            NativeRasterColor opaque=*bitmap->nativeColor;
            if (opaque.alpha) for (std::size_t i=0;i<std::size_t(count);++i) {
                auto* alpha=opaque.samples.data()+i*stride+std::size_t(channels)*bytes;
                if (bytes==4) {alpha[0]=0;alpha[1]=0;alpha[2]=0x80;alpha[3]=0x3f;}
                else std::fill_n(alpha,bytes,std::uint8_t(0xff));
            }
            opaque.preview=content.pixels;
            nativeColor=std::make_shared<const NativeRasterColor>(std::move(opaque));
        }
#endif
        const auto key = selected_, previous = source->assetId;
        auto appearance = properties.appearance;
        LayerMask mask; mask.assetId = mask_id; mask.outsideCoverage = 0;
        appearance.rasterMask = std::move(mask);
        if (!edit([&](DocumentEditor& editor) {
                if (!editor.insertRasterAsset(content_id, std::move(content)).ok()) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (nativeColor) {
                    auto* inserted=findRasterAsset(draft_,content_id);
                    if (!inserted) return false;
                    inserted->nativeColor=std::move(nativeColor);
                }
#endif
                if (!editor.insertRasterAsset(mask_id, std::move(mask_pixels)).ok()) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API) && defined(IISHAREDCANVAS_NATIVE_MASK_API)
                if (nativeMask) {
                    auto* inserted=findRasterAsset(draft_,mask_id);
                    if (!inserted) return false;
                    if (draft_.formatVersion.minor<43) draft_.formatVersion.minor=43;
                    inserted->nativeMask=std::move(nativeMask);
                }
#endif
                if (!editor.setStaticSource(key, content_id).ok() ||
                    !editor.setLayerAppearance(key, std::move(appearance)).ok()) return false;
                return !findAsset(draft_, previous) || !assetReferences(draft_, previous).empty() ||
                       editor.removeAsset(previous).ok();
            }, {DocumentChangeKind::properties, key})) return false;
        return select_layer_mask(key);
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to convert layer transparency");
    }
}
} // namespace congregation::native

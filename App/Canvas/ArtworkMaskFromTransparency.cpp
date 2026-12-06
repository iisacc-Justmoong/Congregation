#include "Artwork.h"
#include <iiFileProvider>

#include <algorithm>
#include <cstdint>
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
    if (std::ranges::any_of(properties.appearance.filters, [](const auto& filter) { return filter.enabled; }) ||
        std::ranges::any_of(properties.appearance.styles.effects, [](const auto& effect) { return effect.enabled; }))
        return fail("Layer effects require unsupported transparency conversion");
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
        const auto key = selected_, previous = source->assetId;
        auto appearance = properties.appearance;
        LayerMask mask; mask.assetId = mask_id; mask.outsideCoverage = 0;
        appearance.rasterMask = std::move(mask);
        if (!edit([&](DocumentEditor& editor) {
                if (!editor.insertRasterAsset(content_id, std::move(content)).ok() ||
                    !editor.insertRasterAsset(mask_id, std::move(mask_pixels)).ok() ||
                    !editor.setStaticSource(key, content_id).ok() ||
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

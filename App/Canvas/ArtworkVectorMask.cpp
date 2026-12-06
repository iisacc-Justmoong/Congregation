#include "Artwork.h"

#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// The caller supplies the new identity; this owner-thread operation borrows
// the current document only until its existing transaction publishes the new
// vector asset and mask together. Locks, collisions and allocation failures
// leave the source, selection and history unchanged.
bool Artwork::create_vector_mask(VectorMaskInitialization initialization, std::string asset_id)
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before creating a vector mask");
    if (initialization != VectorMaskInitialization::reveal_all &&
        initialization != VectorMaskInitialization::hide_all)
        return fail("Invalid vector mask initialization");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || layerRole(*layer) != LayerRole::Artwork)
        return fail("Select an artwork layer before creating a vector mask");
    const auto& properties = layerProperties(*layer);
    if (properties.appearance.vectorMask) return fail("The selected layer already has a vector mask");
    if (asset_id.empty() || findAsset(draft_, asset_id)) return fail("The vector mask asset ID is empty or already in use");
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        auto appearance = properties.appearance;
        LayerMask mask; mask.assetId = asset_id; mask.outsideCoverage = 0;
        mask.inverted = initialization == VectorMaskInitialization::reveal_all;
        appearance.vectorMask = std::move(mask);
        const auto key = selected_;
        // An empty vector has zero coverage inside and outside its viewport.
        // Inversion turns it into a whole-plane white mask without flattening.
        return edit([&](DocumentEditor& editor) {
            return editor.insertVectorAsset(asset_id, {1, 1}, {}).ok() &&
                   editor.setLayerAppearance(key, std::move(appearance)).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to create a vector mask");
    }
}

// Change only the mask's enabled bit. The stored vector and every other mask
// remain owned by the document; identical requests are history-free no-ops.
bool Artwork::set_vector_mask_enabled(bool enabled)
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing a vector mask");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || !layerProperties(*layer).appearance.vectorMask)
        return fail("The selected layer has no vector mask");
    const auto& properties = layerProperties(*layer);
    if (properties.appearance.vectorMask->enabled == enabled) { error_.clear(); return true; }
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        const auto key = selected_;
        auto appearance = properties.appearance;
        appearance.vectorMask->enabled = enabled;
        return edit([&](DocumentEditor& editor) {
            return editor.setLayerAppearance(key, std::move(appearance)).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to change a vector mask");
    }
}

// Remove the reference first, then remove the vector asset only if no layer,
// mask or other document reference still owns it. The enclosing edit makes
// the two changes atomic and restores them together through document history.
bool Artwork::remove_vector_mask()
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before removing a vector mask");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || !layerProperties(*layer).appearance.vectorMask)
        return fail("The selected layer has no vector mask");
    const auto& properties = layerProperties(*layer);
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        const auto key = selected_;
        auto appearance = properties.appearance;
        const auto asset = appearance.vectorMask->assetId;
        appearance.vectorMask.reset();
        return edit([&](DocumentEditor& editor) {
            if (!editor.setLayerAppearance(key, std::move(appearance)).ok()) return false;
            return !assetReferences(draft_, asset).empty() || editor.removeAsset(asset).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to remove a vector mask");
    }
}
} // namespace congregation::native

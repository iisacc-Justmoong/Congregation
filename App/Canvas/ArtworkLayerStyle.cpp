#include "Artwork.h"

#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// Copy only supported layer-style properties. The return value owns every
// effect and does not borrow a mutable layer, document, UI or clipboard.
std::expected<CopiedLayerStyle, std::string> Artwork::copy_layer_style() const
{
    if (!file_.isOpen()) return std::unexpected("The working file is unavailable");
    if (stroke_active() || layer_mask_selected())
        return std::unexpected("Select one layer and finish the current interaction");
    try {
        if (selected_layers().size() != 1) return std::unexpected("Select one visual artwork layer");
        const auto* item = findLayer(draft_, selected_);
        if (!item || layerRole(*item) != LayerRole::Artwork)
            return std::unexpected("Select one visual artwork layer");
        const auto& p = layerProperties(*item);
        return CopiedLayerStyle{p.opacity, p.blendMode, p.appearance.fillOpacity,
                                p.appearance.blendClippedAsGroup, p.appearance.blendIf,
                                p.appearance.styles};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to copy the layer style");
    }
}

// Preflight all targets before the first mutation; Artwork::edit restores the
// draft if an SDK setter rejects any value and commits one owner-bound event.
bool Artwork::paste_layer_style(const CopiedLayerStyle& style)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    try {
        const auto ids = selected_layers();
        if (ids.empty()) return fail("Select at least one visual layer");
        for (const auto& id : ids) {
            const auto* item = findLayer(draft_, id);
            if (!item || layerRole(*item) != LayerRole::Artwork) return fail("A selected layer cannot receive a style");
            const auto locks = draft_.relations.locks.effective(draft_, id);
            if (hasLayerLock(locks, LayerLock::Pixels) || hasLayerLock(locks, LayerLock::Transparency))
                return fail("A selected layer is locked");
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& id : ids) {
                const auto* item = findLayer(draft_, id);
                auto appearance = layerProperties(*item).appearance;
                appearance.styles = style.effects;
                appearance.fillOpacity = style.fill_opacity;
                appearance.blendClippedAsGroup = style.blend_clipped_as_group;
                appearance.blendIf = style.blend_if;
                if (!editor.setLayerAppearance(id, std::move(appearance)).ok() ||
                    !editor.setLayerOpacity(id, style.opacity).ok() ||
                    !editor.setLayerBlendMode(id, style.blend_mode).ok()) return false;
            }
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); (void)bind();
        return fail("Insufficient memory to paste the layer style");
    }
}

// Clear only effect records; blending and every destination-owned attachment
// remain unchanged. As for paste, one rejected target invalidates the batch.
bool Artwork::clear_layer_style()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    try {
        const auto ids = selected_layers();
        if (ids.empty()) return fail("Select at least one visual layer");
        for (const auto& id : ids) {
            const auto* item = findLayer(draft_, id);
            if (!item || layerRole(*item) != LayerRole::Artwork) return fail("A selected layer cannot contain a style");
            const auto locks = draft_.relations.locks.effective(draft_, id);
            if (hasLayerLock(locks, LayerLock::Pixels) || hasLayerLock(locks, LayerLock::Transparency))
                return fail("A selected layer is locked");
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& id : ids) {
                auto appearance = layerProperties(*findLayer(draft_, id)).appearance;
                appearance.styles.effects.clear();
                if (!editor.setLayerAppearance(id, std::move(appearance)).ok()) return false;
            }
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); (void)bind();
        return fail("Insufficient memory to clear the layer style");
    }
}
} // namespace congregation::native

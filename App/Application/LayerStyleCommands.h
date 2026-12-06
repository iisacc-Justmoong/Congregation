#pragma once

#include <iiSharedCanvas>
#include <span>
#include <string>

namespace congregation::native {
// A detached eligibility snapshot. It owns no document, callback or clipboard;
// the external owner recomputes it after every selection or document change.
struct LayerStyleMenuState final {
    bool copy = false, paste = false, clear = false;
    friend bool operator==(const LayerStyleMenuState&, const LayerStyleMenuState&) = default;
};

// Inspect the supplied document without mutating it. Group nodes and mask
// selection cannot be interpreted as ordinary visual layers; a locked target
// blocks the entire edit while still permitting a single-layer read.
[[nodiscard]] inline LayerStyleMenuState layer_style_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected,
    bool group_selected, bool mask_selected, bool has_style, bool idle) noexcept
{
    using namespace iiSharedCanvas;
    if (!idle || group_selected || mask_selected || selected.empty()) return {};
    bool editable = true, has_effect = false;
    for (const auto& id : selected) {
        const auto* layer = findLayer(document, id);
        if (!layer || layerRole(*layer) != LayerRole::Artwork) return {};
        const auto locks = document.relations.locks.effective(document, id);
        if (hasLayerLock(locks, LayerLock::Pixels) || hasLayerLock(locks, LayerLock::Transparency)) editable = false;
        has_effect = has_effect || !layerProperties(*layer).appearance.styles.effects.empty();
    }
    return {selected.size() == 1, editable && has_style, editable && has_effect};
}
} // namespace congregation::native

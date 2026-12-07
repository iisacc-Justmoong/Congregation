#pragma once

#include <iiSharedCanvas>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {
// A detached eligibility snapshot. It owns no document, callback or clipboard;
// the external owner recomputes it after every selection or document change.
struct LayerStyleMenuState final {
    bool copy = false, paste = false, clear = false;
    friend bool operator==(const LayerStyleMenuState&, const LayerStyleMenuState&) = default;
};

// Inspect the supplied document without mutating it. Group properties have
// their own identity and inherited locks, separate from selected layer IDs.
[[nodiscard]] inline LayerStyleMenuState layer_style_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected,
    std::string_view group_selected, bool mask_selected, bool has_style, bool idle) noexcept
{
    using namespace iiSharedCanvas;
    if (!idle || mask_selected) return {};
    if (!group_selected.empty()) {
        const auto* group=document.relations.groups.find(group_selected);
        if (!group) return {};
        bool editable=true;auto ancestor=group_selected;
        for (std::size_t depth=0;!ancestor.empty() && depth<=document.relations.groups.groups().size();++depth) {
            for (const auto& lock:document.relations.locks.groups())
                if (lock.id==ancestor && (hasLayerLock(lock.flags,LayerLock::Pixels) ||
                                          hasLayerLock(lock.flags,LayerLock::Transparency))) editable=false;
            const auto* parent=document.relations.groups.find(ancestor);
            if (!parent) return {};
            ancestor=parent->parentId;
        }
        if (!ancestor.empty()) return {};
        return {true,editable && has_style,editable && !group->appearance.styles.effects.empty()};
    }
    if (selected.empty()) return {};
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
// Retain the legacy boolean preflight: it has no group identity to edit.
[[nodiscard]] inline LayerStyleMenuState layer_style_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected,
    bool group_selected, bool mask_selected, bool has_style, bool idle) noexcept
{
    if (group_selected) return {};
    return layer_style_menu_state(document,selected,std::string_view{},mask_selected,has_style,idle);
}
} // namespace congregation::native

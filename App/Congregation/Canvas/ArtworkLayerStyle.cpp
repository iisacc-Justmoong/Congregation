#include "Artwork.h"

#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// A group's own and ancestor locks govern its compositing properties; child
// content remains untouched. The document owner serializes the whole edit.
bool group_style_locked(const Document& document,std::string_view id)
{
    for (std::size_t depth=0;!id.empty() && depth<=document.relations.groups.groups().size();++depth) {
        for (const auto& entry:document.relations.locks.groups())
            if (entry.id==id && (hasLayerLock(entry.flags,LayerLock::Pixels) ||
                                hasLayerLock(entry.flags,LayerLock::Transparency))) return true;
        const auto* group=document.relations.groups.find(id);
        if (!group) return true;
        id=group->parentId;
    }
    return !id.empty();
}
}

// Copy only supported layer-style properties. The return value owns every
// effect and does not borrow a mutable layer, document, UI or clipboard.
std::expected<CopiedLayerStyle, std::string> Artwork::copy_layer_style(std::string_view group) const
{
    if (!file_.isOpen()) return std::unexpected("The working file is unavailable");
    if (stroke_active() || layer_mask_selected())
        return std::unexpected("Select one layer and finish the current interaction");
    try {
        if (!group.empty()) {
            const auto* target=draft_.relations.groups.find(group);
            if (!target) return std::unexpected("The selected group is unavailable");
            const auto& a=target->appearance;
            return CopiedLayerStyle{a.opacity,a.blendMode,a.fillOpacity,a.blendClippedAsGroup,
                                    a.blendIf,a.styles,target->mode==LayerGroupMode::PassThrough};
        }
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
bool Artwork::paste_layer_style(const CopiedLayerStyle& style,std::string_view group)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    try {
        if (!group.empty()) {
            if (!draft_.relations.groups.find(group)) return fail("The selected group is unavailable");
            if (group_style_locked(draft_,group)) return fail("The selected group is locked");
            LayerGroupAppearance appearance{style.opacity,style.blend_mode,style.fill_opacity,
                                            style.blend_clipped_as_group,style.blend_if,style.effects};
            if (!validateLayerGroupAppearance(appearance).empty() ||
                (style.pass_through && appearance!=LayerGroupAppearance{}))
                return fail("The copied group style is invalid");
            auto relations=draft_.relations;
            if (!relations.groups.setAppearance(group,std::move(appearance)) ||
                !relations.groups.setMode(group,style.pass_through ? LayerGroupMode::PassThrough : LayerGroupMode::Isolated))
                return fail("The selected group could not receive the style");
            return edit([&](DocumentEditor& editor) {
                return editor.setSelectionLayerRelations(std::move(relations)).ok();
            },{DocumentChangeKind::properties});
        }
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
bool Artwork::clear_layer_style(std::string_view group)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    try {
        if (!group.empty()) {
            const auto* target=draft_.relations.groups.find(group);
            if (!target) return fail("The selected group is unavailable");
            if (group_style_locked(draft_,group)) return fail("The selected group is locked");
            if (target->appearance.styles.effects.empty()) return true;
            auto relations=draft_.relations;auto appearance=target->appearance;
            appearance.styles.effects.clear();
            if (!relations.groups.setAppearance(group,std::move(appearance)))
                return fail("The selected group style could not be cleared");
            return edit([&](DocumentEditor& editor) {
                return editor.setSelectionLayerRelations(std::move(relations)).ok();
            },{DocumentChangeKind::properties});
        }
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

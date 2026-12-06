#include "LayerGrouping.h"
#include <algorithm>
#include <new>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Build an independent structural view without copying raster/media assets.
// Relationship validation only reads layer IDs, parents and artboard scopes.
bool valid_planned_relations(const Document& source, const LayerGroupingPlan& plan)
{
    Document structure;
    structure.layers.reserve(plan.order.size());
    for (const auto& id : plan.order) {
        const auto* layer = findLayer(source, id);
        if (!layer) return false;
        structure.layers.push_back(*layer);
    }
    return plan.relations.validate(structure).empty();
}
}

std::expected<LayerGroupingPlan, std::string> plan_layer_group(
    const Document& document, std::span<const std::string> selected,
    std::string group_id, std::string name)
{
    try {
        if (selected.empty() || group_id.empty() || name.empty() ||
            findLayer(document, group_id) || document.relations.groups.find(group_id) ||
            !document.relations.validate(document).empty())
            return std::unexpected("Invalid group identity, selection or document relationships");
        std::unordered_set<std::string_view> wanted;
        for (const auto& id : selected)
            if (id.empty() || !wanted.insert(id).second || !findLayer(document,id))
                return std::unexpected("Selected layers must be present and distinct");
        std::optional<std::string> parent;
        std::optional<std::optional<std::string>> artboard;
        std::size_t first=document.layers.size(), last=0;
        for (std::size_t i=0;i<document.layers.size();++i) {
            const auto& properties=layerProperties(document.layers[i]);
            if (!wanted.contains(properties.id)) continue;
            const std::string owner(document.relations.groups.groupOf(properties.id));
            if ((parent && *parent != owner) || (artboard && *artboard != properties.artboardId))
                return std::unexpected("Selected layers must have one parent and artboard");
            parent=owner; artboard.emplace(properties.artboardId);
            first=std::min(first,i); last=std::max(last,i);
        }
        if (!parent || !artboard) return std::unexpected("Select a visual layer");
        std::size_t depth=0;
        for (auto id=std::string_view(*parent); !id.empty();) {
            const auto* group=document.relations.groups.find(id);
            if (!group || ++depth >= 256) return std::unexpected("The group nesting limit would be exceeded");
            id=group->parentId;
        }
        // Moving a noncontiguous selection affects the intervening stack, too.
        // Until clipping chains can be moved atomically, reject them rather
        // than changing which base layer a clipped layer depends on.
        for (std::size_t i=first; i<=last; ++i) {
            const auto& p=layerProperties(document.layers[i]);
            if (p.appearance.clippedToBelow ||
                hasLayerLock(document.relations.locks.effective(document,p.id),LayerLock::Structure))
                return std::unexpected("A layer in the affected stack is clipped or structurally locked");
        }
        if (last+1<document.layers.size() && layerProperties(document.layers[last+1]).appearance.clippedToBelow)
            return std::unexpected("Grouping would affect a clipping chain");
        LayerGroupingPlan plan; plan.relations=document.relations;
        plan.order.reserve(document.layers.size());
        for (std::size_t i=0;i<=last;++i) {
            const auto& id=layerProperties(document.layers[i]).id;
            if (!wanted.contains(id)) plan.order.push_back(id);
        }
        for (std::size_t i=0;i<=last;++i) {
            const auto& id=layerProperties(document.layers[i]).id;
            if (wanted.contains(id)) plan.order.push_back(id);
        }
        for (std::size_t i=last+1;i<document.layers.size();++i)
            plan.order.push_back(layerProperties(document.layers[i]).id);
        if (!plan.relations.groups.insert({group_id,std::move(name),*parent,LayerGroupMode::PassThrough,true}))
            return std::unexpected("Cannot create the group");
        for (const auto& id : selected)
            if (!plan.relations.groups.assign(id,group_id)) return std::unexpected("Cannot assign a selected layer");
        if (!valid_planned_relations(document,plan)) return std::unexpected("Grouping violates document relationships");
        return plan;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to group layers"); }
}

std::expected<LayerGroupingPlan, std::string> plan_layer_ungroup(const Document& document, std::string_view id)
{
    try {
        const auto* group=document.relations.groups.find(id);
        if (!group || !document.relations.validate(document).empty()) return std::unexpected("Group not found or invalid");
        // Removing the group would otherwise silently discard its independent
        // coverage, even when the mask is temporarily disabled. Preserve it
        // until ungrouping can transfer that coverage without visual changes.
        if (group->mask) return std::unexpected("A masked group cannot be ungrouped without losing its mask");
        if (!group->visible || group->mode != LayerGroupMode::PassThrough)
            return std::unexpected("Hidden or isolated groups cannot yet be ungrouped safely");
        for (const auto& lock:document.relations.locks.groups())
            if (lock.id==id && lock.flags!=LayerLock::None)
                return std::unexpected("The group has inherited locks");
        for (const auto& layer:document.layers) {
            const auto& p=layerProperties(layer);
            const auto owner=document.relations.groups.groupOf(p.id);
            if (!owner.empty() && document.relations.groups.descendsFrom(owner,id) &&
                hasLayerLock(document.relations.locks.effective(document,p.id),LayerLock::Structure))
                return std::unexpected("A descendant is structurally locked");
        }
        const std::string target(id), parent=group->parentId;
        // Ungrouping changes the direct scope of members and can silently
        // retarget clipping to a different base. Until the complete chain can
        // be preserved, do not publish a potentially different composite.
        for (const auto& layer:document.layers) {
            const auto& p=layerProperties(layer);
            const auto owner=document.relations.groups.groupOf(p.id);
            if (p.appearance.clippedToBelow && (owner==target || owner==parent))
                return std::unexpected("Ungrouping clipped layers is not yet supported");
        }
        LayerGroupingPlan plan; plan.relations=document.relations; plan.order.reserve(document.layers.size());
        for (const auto& layer:document.layers) plan.order.push_back(layerProperties(layer).id);
        for (const auto& child:document.relations.groups.groups())
            if (child.parentId==target && !plan.relations.groups.setParent(child.id,parent))
                return std::unexpected("Cannot retain a nested group");
        for (const auto& member:document.relations.groups.memberships())
            if (member.groupId==target && !plan.relations.groups.assign(member.layerId,parent))
                return std::unexpected("Cannot retain a group member");
        if (!plan.relations.groups.erase(target) || !valid_planned_relations(document,plan))
            return std::unexpected("Ungrouping violates document relationships");
        return plan;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to ungroup layers"); }
}

std::expected<SelectionLayerRelations, std::string> plan_layer_into_group(
    const Document& document, std::string_view layer_id, std::string_view group_id)
{
    try {
        const auto* layer=findLayer(document,std::string(layer_id));
        const auto* group=document.relations.groups.find(group_id);
        if (!layer || !group || !document.relations.validate(document).empty())
            return std::unexpected("Layer, group or document relationships are invalid");
        const auto owner=document.relations.groups.groupOf(layer_id);
        if (owner==group_id) return document.relations;
        if (owner!=group->parentId)
            return std::unexpected("The layer and destination group must be siblings");
        if (hasLayerLock(document.relations.locks.effective(document,layer_id),LayerLock::Structure))
            return std::unexpected("The layer is structurally locked");
        // The destination may have a lock even though the source does not
        // inherit it yet. Inspect the whole destination ancestry explicitly.
        for (auto id=group_id; !id.empty();) {
            const auto* ancestor=document.relations.groups.find(id);
            if (!ancestor || !ancestor->visible)
                return std::unexpected("The destination group is unavailable or hidden");
            for (const auto& lock:document.relations.locks.groups())
                if (lock.id==id && hasLayerLock(lock.flags,LayerLock::Structure))
                    return std::unexpected("The destination group is structurally locked");
            id=ancestor->parentId;
        }
        for (std::size_t i=0;i<document.layers.size();++i) {
            const auto& p=layerProperties(document.layers[i]);
            if (p.id!=layer_id) continue;
            if (p.appearance.clippedToBelow ||
                (i+1<document.layers.size() && layerProperties(document.layers[i+1]).appearance.clippedToBelow))
                return std::unexpected("Moving the layer would split a clipping chain");
            break;
        }
        auto relations=document.relations;
        if (!relations.groups.assign(std::string(layer_id),std::string(group_id)) ||
            !relations.validate(document).empty())
            return std::unexpected("Moving the layer would violate group relationships");
        return relations;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to move the layer into the group");
    }
}
} // namespace congregation::native

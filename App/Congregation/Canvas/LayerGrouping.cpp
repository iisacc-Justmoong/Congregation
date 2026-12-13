#include "LayerGrouping.h"
#include <algorithm>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Build an independent structural view without copying raster/media assets.
// Relationship validation only reads layer IDs, parents and artboard scopes.
bool valid_planned_relations(const Document& source, const LayerGroupingPlan& plan)
{
    Document structure;
    // Relationships also reference artboards through document guides. Keep
    // those lightweight identities in the detached structural projection.
    structure.artboards=source.artboards;
    structure.layers.reserve(plan.order.size());
    for (const auto& id : plan.order) {
        const auto* layer = findLayer(source, id);
        if (!layer) return false;
        structure.layers.push_back(*layer);
    }
    return plan.relations.validate(structure).empty();
}

// Resolve the same adjacent same-artboard clipping bases used by document
// validation. A scope change terminates a chain. Comparing owned identities
// before and after ungrouping ensures no clipped layer silently changes base.
std::optional<std::unordered_map<std::string,std::string>> clipping_bases(
    const Document& source,const SelectionLayerRelations& relations)
{
    struct Scope {std::string group,base;bool initialized=false;};
    std::unordered_map<std::string,Scope> scopes;
    std::unordered_map<std::string,std::string> result;
    for (const auto& layer:source.layers) {
        if (layerRole(layer)!=LayerRole::Artwork) continue;
        const auto& p=layerProperties(layer);
        auto& scope=scopes[p.artboardId.value_or(std::string{})];
        const auto group=std::string(relations.groups.groupOf(p.id));
        if (!scope.initialized || scope.group!=group) {scope={group,{},true};}
        if (p.appearance.clippedToBelow) {
            if (scope.base.empty()) return {};
            result.emplace(p.id,scope.base);
        } else scope.base=p.id;
    }
    return result;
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

std::expected<LayerGroupingPlan, std::string> plan_layer_nodes_group(
    const Document& document, std::span<const std::string> selected,
    std::string group_id, std::string name)
{
    try {
        const auto& tree=document.relations.groups;
        if (selected.empty() || group_id.empty() || name.empty() || findLayer(document,group_id) ||
            findAudioTrack(document,group_id) || tree.find(group_id) ||
            !document.relations.validate(document).empty())
            return std::unexpected("Invalid group identity, selection or document relationships");
        std::unordered_set<std::string_view> wanted;
        std::optional<std::string> parent;
        for (const auto& id:selected) {
            if (id.empty() || !wanted.insert(id).second)
                return std::unexpected("Selected rows must be distinct");
            const auto* group=tree.find(id);
            const auto* layer=findLayer(document,id);
            if (!group && !layer) return std::unexpected("A selected row is unavailable");
            const std::string owner=group ? group->parentId : std::string(tree.groupOf(id));
            if (parent && *parent!=owner) return std::unexpected("Selected rows must have one parent");
            parent=owner;
            if (group) {
                if (hasLayerLock(document.relations.locks.effectiveGroup(document,id),LayerLock::Structure))
                    return std::unexpected("A selected group is structurally locked");
            } else if (hasLayerLock(document.relations.locks.effective(document,id),LayerLock::Structure))
                return std::unexpected("A selected layer is structurally locked");
        }
        const auto siblings=layerGroupChildren(document,*parent);
        std::size_t top=0,found=0;
        for (std::size_t i=0;i<siblings.size();++i) if (wanted.contains(siblings[i])) {top=i;++found;}
        if (found!=selected.size()) return std::unexpected("Selected rows are not present in their parent stack");
        std::vector<std::string> groupedRows,parentRows;
        for (std::size_t i=0;i<siblings.size();++i) {
            if (wanted.contains(siblings[i])) groupedRows.push_back(siblings[i]);
            else parentRows.push_back(siblings[i]);
            if (i==top) parentRows.push_back(group_id);
        }
        std::unordered_set<std::string_view> moving;
        std::optional<std::optional<std::string>> artboard;
        std::size_t first=document.layers.size(),last=0;
        for (std::size_t i=0;i<document.layers.size();++i) {
            const auto& p=layerProperties(document.layers[i]);
            bool include=wanted.contains(p.id);
            const auto owner=tree.groupOf(p.id);
            if (!include && !owner.empty()) for (const auto& id:selected)
                if (tree.find(id) && tree.descendsFrom(owner,id)) {include=true;break;}
            if (!include) continue;
            if (artboard && *artboard!=p.artboardId)
                return std::unexpected("Selected rows must belong to one artboard");
            artboard.emplace(p.artboardId);
            moving.insert(p.id); first=std::min(first,i);last=std::max(last,i);
        }
        // The highest selected row may itself be empty. Include occupied
        // sibling rows below it when finding the new group's insertion point.
        if (!moving.empty()) for (std::size_t i=0;i<=top;++i) {
            const auto& row=siblings[i];
            if (const auto position=layerIndex(document,row)) last=std::max(last,*position);
            else if (tree.find(row)) for (std::size_t j=0;j<document.layers.size();++j)
                if (tree.descendsFrom(tree.groupOf(layerProperties(document.layers[j]).id),row))
                    last=std::max(last,j);
        }
        for (const auto& child:tree.groups()) for (const auto& id:selected)
            if (tree.find(id) && tree.descendsFrom(child.id,id) &&
                hasLayerLock(document.relations.locks.effectiveGroup(document,child.id),LayerLock::Structure))
                return std::unexpected("A descendant group is structurally locked");
        if (!moving.empty()) for (std::size_t i=first;i<=last;++i) {
            const auto& id=layerProperties(document.layers[i]).id;
            if (hasLayerLock(document.relations.locks.effective(document,id),LayerLock::Structure))
                return std::unexpected("A layer in the affected stack is structurally locked");
        }
        LayerGroupingPlan plan;plan.relations=document.relations;
        plan.order.reserve(document.layers.size());
        if (moving.empty()) {
            for (const auto& layer:document.layers) plan.order.push_back(layerProperties(layer).id);
        } else {
            for (std::size_t i=0;i<=last;++i) {
                const auto& id=layerProperties(document.layers[i]).id;
                if (!moving.contains(id)) plan.order.push_back(id);
            }
            for (std::size_t i=0;i<=last;++i) {
                const auto& id=layerProperties(document.layers[i]).id;
                if (moving.contains(id)) plan.order.push_back(id);
            }
            for (std::size_t i=last+1;i<document.layers.size();++i)
                plan.order.push_back(layerProperties(document.layers[i]).id);
        }
        LayerGroup enclosing{group_id,std::move(name),*parent,LayerGroupMode::PassThrough,true};
        if (!plan.relations.groups.insert(std::move(enclosing))) return std::unexpected("Cannot create the group");
        for (const auto& id:selected) {
            if (tree.find(id)) {
                if (!plan.relations.groups.setParent(id,group_id)) return std::unexpected("Cannot move a selected group");
            } else if (!plan.relations.groups.assign(id,group_id))
                return std::unexpected("Cannot assign a selected layer");
        }
        // Rebuild only empty-row anchors in the two affected sibling stacks.
        // Group IDs as anchors preserve positions even between two groups.
        const auto anchorRows=[&](const std::vector<std::string>& rows) {
            for (std::size_t i=0;i<rows.size();++i) {
                const auto* value=plan.relations.groups.find(rows[i]);
                if (!value) continue;
                bool empty=true;
                for (const auto& layer:document.layers)
                    if (plan.relations.groups.descendsFrom(
                            plan.relations.groups.groupOf(layerProperties(layer).id),rows[i])) {empty=false;break;}
                if (!empty) continue;
                const std::string anchor=i ? rows[i-1] : std::string{};
                if (value->emptyAboveLayerId==anchor) continue;
                if (tree.find(rows[i]) &&
                    hasLayerLock(document.relations.locks.effectiveGroup(document,rows[i]),LayerLock::Structure)) return false;
                if (!plan.relations.groups.setEmptyGroupAnchor(rows[i],anchor)) return false;
            }
            return true;
        };
        if (!anchorRows(parentRows) || !anchorRows(groupedRows))
            return std::unexpected("Cannot preserve an empty group's locked position");
        for (const auto& group:plan.relations.groups.groups()) {
            auto id=std::string_view(group.id);std::size_t depth=0;
            while (!id.empty()) {
                const auto* ancestor=plan.relations.groups.find(id);
                if (!ancestor || ++depth>256) return std::unexpected("The group nesting limit would be exceeded");
                id=ancestor->parentId;
            }
        }
        if (!valid_planned_relations(document,plan)) return std::unexpected("Grouping violates document relationships");
        Document ordered;ordered.layers.reserve(plan.order.size());
        for (const auto& id:plan.order) ordered.layers.push_back(*findLayer(document,id));
        const auto before=clipping_bases(document,document.relations),after=clipping_bases(ordered,plan.relations);
        if (!before || !after || *before!=*after)
            return std::unexpected("Grouping would change a clipping base");
        return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to group rows");}
}

static std::expected<LayerGroupingPlan, std::string> plan_layer_ungroup_impl(
    const Document& document, std::string_view id, bool discard_group_properties,
    bool preserve_clipping, bool preserve_hidden)
{
    try {
        const auto* group=document.relations.groups.find(id);
        if (!group || !document.relations.validate(document).empty()) return std::unexpected("Group not found or invalid");
        if (group->appearance!=LayerGroupAppearance{} && !discard_group_properties)
            return std::unexpected("The group appearance cannot be retained when ungrouping");
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        if (group->vectorMask && !discard_group_properties)
            return std::unexpected("The group vector mask cannot be retained when ungrouping");
#endif
        // A sole child group receives the exact same coverage at the same
        // compositing boundary. Multiple children or an already masked
        // child cannot safely absorb it without changing the composite.
        std::optional<std::string> mask_recipient,mask_layer;
        if (group->mask && !discard_group_properties) {
            for (const auto& child:document.relations.groups.groups()) if (child.parentId==id) {
                if (mask_recipient || child.mask) return std::unexpected("The group mask cannot be transferred safely");
                mask_recipient=child.id;
            }
            for (const auto& member:document.relations.groups.memberships()) if (member.groupId==id) {
                if (mask_layer || mask_recipient) return std::unexpected("The group mask cannot be transferred safely");
                mask_layer=member.layerId;
            }
            if (!mask_recipient && !mask_layer)
                return std::unexpected("The group mask cannot be transferred safely");
            if (mask_layer) {
                const auto* layer=findLayer(document,*mask_layer);
                const auto ordinary=[&](const std::string& id) {
                    const auto* asset=findAsset(document,id);
                    return asset && (std::holds_alternative<RasterAsset>(*asset) ||
                        std::holds_alternative<ChunkedRasterAsset>(*asset) || std::holds_alternative<VectorAsset>(*asset) ||
                        std::holds_alternative<VideoAsset>(*asset));
                };
                bool ordinary_content=layer!=nullptr;
                if (layer) {
                    if (const auto* source=staticLayerSource(*layer)) ordinary_content=ordinary(source->assetId);
                    else for (const auto& frame:document.frames) for (const auto& key:frame.keyframes)
                        if (key.layerId==*mask_layer && !ordinary(key.assetId)) ordinary_content=false;
                }
                if (!layer || layerProperties(*layer).blendMode!=RasterBlendMode::SourceOver ||
                    (!std::holds_alternative<StaticBitmapLayer>(*layer) && !std::holds_alternative<DynamicBitmapLayer>(*layer) &&
                     !std::holds_alternative<StaticVectorLayer>(*layer) && !std::holds_alternative<DynamicVectorLayer>(*layer) &&
                     !std::holds_alternative<VideoLayer>(*layer)) ||
                    !ordinary_content || (group->mask->enabled &&
                        std::ranges::any_of(layerProperties(*layer).appearance.styles.effects,[](const auto& effect){return effect.enabled;})) ||
                    document.relations.locks.effective(document,*mask_layer)!=LayerLock::None ||
                    (layerProperties(*layer).appearance.rasterMask && !layerProperties(*layer).appearance.maskStackEnabled))
                    return std::unexpected("The group mask cannot be transferred to this layer safely");
            }
        }
        if (((!group->visible && !preserve_hidden) || group->mode != LayerGroupMode::PassThrough) && !discard_group_properties)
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
        const auto siblings=layerGroupChildren(document,parent);
        const auto childRows=layerGroupChildren(document,target);
        const auto groupRow=std::ranges::find(siblings,target);
        if (groupRow==siblings.end()) return std::unexpected("The group is missing from its parent stack");
        std::vector<std::string> resultingRows;
        for (const auto& row:siblings) {
            if (row==target) resultingRows.insert(resultingRows.end(),childRows.begin(),childRows.end());
            else resultingRows.push_back(row);
        }
        for (const auto& child:document.relations.groups.groups())
            if (document.relations.groups.descendsFrom(child.id,target) &&
                hasLayerLock(document.relations.locks.effectiveGroup(document,child.id),LayerLock::Structure))
                return std::unexpected("A descendant group is structurally locked");
        // Ungrouping changes the direct scope of members and can silently
        // retarget clipping to a different base. Until the complete chain can
        // be preserved, do not publish a potentially different composite.
        for (const auto& layer:document.layers) {
            const auto& p=layerProperties(layer);
            const auto owner=document.relations.groups.groupOf(p.id);
            if (!preserve_clipping && p.appearance.clippedToBelow && (owner==target || owner==parent))
                return std::unexpected("Ungrouping clipped layers is not yet supported");
        }
        LayerGroupingPlan plan; plan.relations=document.relations; plan.order.reserve(document.layers.size());
        const auto linked=plan.relations.links.component(target);
        std::vector<std::string> children;
        for (const auto& child:document.relations.groups.groups()) if (child.parentId==target) children.push_back(child.id);
        for (const auto& member:document.relations.groups.memberships()) if (member.groupId==target) children.push_back(member.layerId);
        if (!group->visible && preserve_hidden) {
            for (const auto& child:document.relations.groups.groups()) if (child.parentId==target && child.visible)
                if (!plan.relations.groups.setVisible(child.id,false))
                    return std::unexpected("Cannot preserve group visibility");
            for (const auto& member:document.relations.groups.memberships()) if (member.groupId==target) {
                const auto* layer=findLayer(document,member.layerId);
                if (!layer) return std::unexpected("A group member is unavailable");
                if (layerProperties(*layer).visible) plan.hidden_layers.push_back(member.layerId);
            }
        }
        plan.relations.links.removeNodePreservingLinks(target);
        // Once a linked group is removed, retain its former link behavior by
        // attaching each direct child to the surviving component. No layer or
        // group content is changed while preparing this detached candidate.
        const auto representative=std::ranges::find_if(linked,[&](const auto& id){return id!=target;});
        if (representative!=linked.end()) for (const auto& child:children) {
            if (child==*representative) continue;
            const auto component=plan.relations.links.component(*representative);
            if (std::ranges::find(component,child)==component.end())
                (void)plan.relations.links.connect(*representative,child);
        }
        if (mask_layer) plan.transferred_mask=std::pair{*mask_layer,*group->mask};
        for (const auto& layer:document.layers) plan.order.push_back(layerProperties(layer).id);
        if (mask_recipient && !plan.relations.groups.setMask(*mask_recipient,group->mask))
            return std::unexpected("Cannot retain the group mask");
        for (const auto& child:document.relations.groups.groups())
            if (child.parentId==target && !plan.relations.groups.setParent(child.id,parent))
                return std::unexpected("Cannot retain a nested group");
        for (const auto& member:document.relations.groups.memberships())
            if (member.groupId==target && !plan.relations.groups.assign(member.layerId,parent))
                return std::unexpected("Cannot retain a group member");
        if (!plan.relations.groups.erase(target)) return std::unexpected("Cannot remove the group");
        // Rebuild empty-row anchors from the exact pre-removal sibling order.
        // This also preserves rows that were anchored to the removed group.
        for (std::size_t i=0;i<resultingRows.size();++i) {
            const auto& row=resultingRows[i];const auto* value=plan.relations.groups.find(row);
            if (!value) continue;
            bool empty=true;
            for (const auto& layer:document.layers)
                if (plan.relations.groups.descendsFrom(
                        plan.relations.groups.groupOf(layerProperties(layer).id),row)) {empty=false;break;}
            if (!empty) continue;
            const std::string anchor=i ? resultingRows[i-1] : std::string{};
            if (value->emptyAboveLayerId==anchor) continue;
            if (hasLayerLock(document.relations.locks.effectiveGroup(document,row),LayerLock::Structure) ||
                !plan.relations.groups.setEmptyGroupAnchor(row,anchor))
                return std::unexpected("Cannot preserve an empty group's locked position");
        }
        if (!valid_planned_relations(document,plan))
            return std::unexpected("Ungrouping violates document relationships");
        if (preserve_clipping) {
            const auto before=clipping_bases(document,document.relations),after=clipping_bases(document,plan.relations);
            if (!before || !after || *before!=*after)
                return std::unexpected("Ungrouping would change a clipping base");
        }
        return plan;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to ungroup layers"); }
}

std::expected<LayerGroupingPlan, std::string> plan_layer_ungroup(
    const Document& document,std::string_view id,bool discard_group_properties,bool preserve_clipping)
{
    return plan_layer_ungroup_impl(document,id,discard_group_properties,preserve_clipping,false);
}

std::expected<LayerGroupingPlan, std::string> plan_layer_node_ungroup(
    const Document& document,std::string_view id,bool discard_group_properties,bool preserve_clipping)
{
    return plan_layer_ungroup_impl(document,id,discard_group_properties,preserve_clipping,true);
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

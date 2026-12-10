#include "Artwork.h"

#include <algorithm>
#include <new>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Resolve logical group/layer identities to a detached, document-ordered
// visual projection. The document owns every referenced ID and remains
// immutable for the duration of this synchronous query.
std::optional<std::vector<std::string>> project_nodes(const Document& document,
                                                       std::span<const std::string> nodes)
{
    std::unordered_set<std::string_view> seen;
    std::unordered_set<std::string_view> layers;
    const auto& tree=document.relations.groups;
    for (const auto& layer:document.layers) layers.insert(layerProperties(layer).id);
    for (const auto& id:nodes) {
        if (id.empty() || !seen.insert(id).second || (!layers.contains(id) && !tree.find(id))) return {};
    }
    std::vector<std::string> result;
    for (const auto& layer:document.layers) {
        const auto& id=layerProperties(layer).id;
        bool selected=seen.contains(id);
        auto parent=tree.groupOf(id);
        for (std::size_t depth=0;!selected && !parent.empty() && depth<=tree.groups().size();++depth) {
            if (seen.contains(parent)) {selected=true;break;}
            const auto* group=tree.find(parent);
            if (!group) return {};
            parent=group->parentId;
        }
        if (selected) result.push_back(id);
    }
    return result;
}

struct LinkedNodeProjection final {
    std::vector<std::string> nodes, layers, groups;
};
// Traverse persistent edges and, when requested for a transform, expand each
// reached group to its nested groups and layers. All state is caller-owned;
// traversal never mutates a document or retains its storage.
LinkedNodeProjection project_linked_nodes(const Document& document,std::span<const std::string> seeds,
                                           bool expand_groups)
{
    std::unordered_map<std::string_view,std::vector<std::string_view>> adjacent;
    for (const auto& edge:document.relations.links.edges()) {
        adjacent[edge.first].push_back(edge.second); adjacent[edge.second].push_back(edge.first);
    }
    const auto& tree=document.relations.groups;
    std::unordered_set<std::string_view> layerIds;
    for (const auto& layer:document.layers) layerIds.insert(layerProperties(layer).id);
    std::unordered_map<std::string_view,std::vector<std::string_view>> children;
    if (expand_groups) {
        for (const auto& group:tree.groups()) if (!group.parentId.empty()) children[group.parentId].push_back(group.id);
        for (const auto& member:tree.memberships()) children[member.groupId].push_back(member.layerId);
    }
    std::vector<std::string> pending(seeds.begin(),seeds.end());
    std::unordered_set<std::string> visited;
    LinkedNodeProjection result;
    while (!pending.empty()) {
        auto id=std::move(pending.back()); pending.pop_back();
        if (!visited.insert(id).second) continue;
        if (!tree.find(id) && !layerIds.contains(id)) continue;
        result.nodes.push_back(id);
        if (const auto found=adjacent.find(id);found!=adjacent.end())
            for (const auto& neighbor:found->second) pending.emplace_back(neighbor);
        if (expand_groups) if (const auto found=children.find(id);found!=children.end())
            for (const auto child:found->second) pending.emplace_back(child);
    }
    for (const auto& layer:document.layers) {
        const auto& id=layerProperties(layer).id;
        if (visited.contains(id)) result.layers.push_back(id);
    }
    for (const auto& group:tree.groups()) if (visited.contains(group.id)) result.groups.push_back(group.id);
    return result;
}
} // namespace

// Build the selection off to the side, then publish it once. The caller owns
// the input strings; no document history or external state is modified.
bool Artwork::select_layers(std::vector<std::string> ids, std::string active)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before selecting layers");
    try {
        std::unordered_set<std::string_view> requested;
        for (const auto& id : ids) {
            if (id.empty() || !requested.insert(id).second)
                return fail("Layer selection contains a missing or duplicate layer");
        }
        if ((ids.empty() && !active.empty()) || (!ids.empty() && !requested.contains(active)))
            return fail("The active layer must be in the selection");
        std::vector<std::string> ordered;
        ordered.reserve(ids.size());
        for (const auto& layer : draft_.layers) {
            const auto& id = layerProperties(layer).id;
            if (requested.contains(id)) ordered.push_back(id);
        }
        if (ordered.size() != ids.size()) return fail("Layer selection contains a missing or duplicate layer");
        const bool different = selected_layers() != ordered || selected_ != active || !mask_edit_layer_.empty() ||
                               !selected_layer_nodes_.empty();
        if (!different) { error_.clear(); return true; }
        selected_layer_nodes_.clear(); selected_node_projection_.clear(); selected_node_active_.clear();
        selected_node_layer_anchor_.clear();
        auto anchor = active;
        selected_.swap(active); mask_edit_layer_.clear();group_mask_edit_group_.clear();
        if (ordered.size() > 1) { multi_selected_layers_.swap(ordered); multi_selection_anchor_.swap(anchor); }
        else { multi_selected_layers_.clear(); multi_selection_anchor_.clear(); }
        (void)bind(); error_.clear(); notify_selection(); return true;
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to select layers"); }
}

bool Artwork::select_layer_nodes(std::vector<std::string> ids,std::string active)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before selecting layers");
    try {
        const auto& tree=draft_.relations.groups;
        if (!project_nodes(draft_,ids) || (ids.empty() != active.empty()) ||
            (!active.empty() && std::ranges::find(ids,active)==ids.end()))
            return fail("Layer selection contains a missing or duplicate row");
        // A selected parent already represents its descendants. Canonicalize
        // overlapping row ranges instead of moving a descendant twice.
        std::unordered_set<std::string_view> requested(ids.begin(),ids.end());
        std::vector<std::string> canonical;
        for (const auto& id:ids) {
            const auto group=tree.find(id);
            auto parent=group ? std::string_view(group->parentId) : tree.groupOf(id);
            bool covered=false;
            for (std::size_t depth=0;!parent.empty() && depth<=tree.groups().size();++depth) {
                if (requested.contains(parent)) {covered=true;break;}
                const auto* ancestor=tree.find(parent);
                if (!ancestor) return fail("The selected group hierarchy is invalid");
                parent=ancestor->parentId;
            }
            if (!covered) canonical.push_back(id);
        }
        if (!active.empty() && std::ranges::find(canonical,active)==canonical.end()) {
            const auto* group=tree.find(active);
            auto parent=group ? std::string_view(group->parentId) : tree.groupOf(active);
            for (std::size_t depth=0;!parent.empty() && depth<=tree.groups().size();++depth) {
                if (std::ranges::find(canonical,parent)!=canonical.end()) {active=std::string(parent);break;}
                const auto* ancestor=tree.find(parent);
                if (!ancestor) return fail("The selected group hierarchy is invalid");
                parent=ancestor->parentId;
            }
        }
        auto projected=project_nodes(draft_,canonical);
        if (!projected) return fail("The selected rows changed");
        std::string visual;
        if (findLayer(draft_,active)) visual=active;
        else if (tree.find(active)) {
            for (const auto& id:*projected)
                if (tree.descendsFrom(tree.groupOf(id),active)) {visual=id;break;}
        }
        if (visual.empty() && !projected->empty()) visual=projected->back();
        const bool different=selected_layer_nodes()!=canonical || selected_layers()!=*projected ||
                             selected_!=visual || !mask_edit_layer_.empty() || !group_mask_edit_group_.empty();
        if (!different) {error_.clear();return true;}
        auto anchor=visual,nodeLayerAnchor=visual,storedActive=active;
        auto storedProjection=*projected;
        selected_.swap(visual); mask_edit_layer_.clear();group_mask_edit_group_.clear();
        if (projected->size()>1) {multi_selected_layers_.swap(*projected);multi_selection_anchor_.swap(anchor);}
        else {multi_selected_layers_.clear();multi_selection_anchor_.clear();}
        selected_layer_nodes_.swap(canonical);selected_node_projection_.swap(storedProjection);
        selected_node_active_.swap(storedActive);selected_node_layer_anchor_.swap(nodeLayerAnchor);
        (void)bind();error_.clear();notify_selection();return true;
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to select layer rows");}
}

std::vector<std::string> Artwork::selected_layer_nodes() const
{
    if (!selected_layer_nodes_.empty() && selected_node_layer_anchor_==selected_ &&
        selected_node_projection_==selected_layers()) {
        const auto current=project_nodes(draft_,selected_layer_nodes_);
        if (current && *current==selected_node_projection_) return selected_layer_nodes_;
    }
    return selected_layers();
}

bool Artwork::selected_nodes_include_group() const
{
    const auto nodes=selected_layer_nodes();
    return std::ranges::any_of(nodes,[&](const auto& id) {
        return draft_.relations.groups.find(id)!=nullptr;
    });
}

std::string Artwork::active_layer_node() const
{
    const auto nodes=selected_layer_nodes();
    if (!selected_layer_nodes_.empty() && selected_node_layer_anchor_==selected_ && nodes==selected_layer_nodes_ &&
        !selected_node_active_.empty() && std::ranges::find(nodes,selected_node_active_)!=nodes.end())
        return selected_node_active_;
    return std::ranges::find(nodes,selected_)!=nodes.end() ? selected_ : nodes.empty() ? std::string{} : nodes.back();
}

std::vector<std::string> Artwork::linked_transform_layers() const
{
    const auto selected=selected_layer_nodes();
    return project_linked_nodes(draft_,selected,true).layers;
}

std::vector<std::string> Artwork::linked_transform_groups() const
{
    const auto selected=selected_layer_nodes();
    return project_linked_nodes(draft_,selected,true).groups;
}

bool Artwork::select_linked_layers()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before selecting linked layers");
    try {
        const auto selected=selected_layer_nodes();
        auto ids=project_linked_nodes(draft_,selected,false).nodes;
        if (ids.empty()) return fail("Select a layer first");
        return select_layer_nodes(std::move(ids),active_layer_node());
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to select linked layers"); }
}

bool Artwork::set_selected_layer_nodes_visible(bool visible)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing visibility");
    try {
        const auto nodes=selected_layer_nodes();
        if (nodes.empty()) return fail("Select a layer or group first");
        auto relations=draft_.relations;
        std::vector<std::string> layers;
        bool groupsChanged=false,changed=false;
        for (const auto& id:nodes) {
            if (const auto* group=relations.groups.find(id)) {
                if (group->visible!=visible) {
                    if (!relations.groups.setVisible(id,visible)) return fail("The selected group is unavailable");
                    groupsChanged=true;changed=true;
                }
            } else if (const auto* layer=findLayer(draft_,id)) {
                if (layerProperties(*layer).visible!=visible) {layers.push_back(id);changed=true;}
            } else return fail("A selected row no longer exists");
        }
        if (!changed) {error_.clear();return true;}
        return edit([&](DocumentEditor& editor) {
            for (const auto& id:layers) if (!editor.setLayerVisible(id,visible).ok()) return false;
            return !groupsChanged || editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to change layer visibility");}
}

bool Artwork::toggle_selected_layer_nodes_visible()
{
    try {
        const auto nodes=selected_layer_nodes();
        if (nodes.empty()) return fail("Select a layer or group first");
        bool anyVisible=false;
        for (const auto& id:nodes) {
            if (const auto* group=draft_.relations.groups.find(id)) anyVisible=anyVisible || group->visible;
            else if (const auto* layer=findLayer(draft_,id)) anyVisible=anyVisible || layerProperties(*layer).visible;
            else return fail("A selected row no longer exists");
        }
        return set_selected_layer_nodes_visible(!anyVisible);
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to change layer visibility");}
}

// Publish a validated copy through DocumentEditor so lock checks and durable
// history remain identical to all other relationship edits. Empty or repeated
// operations do not create history entries.
bool Artwork::set_selected_layers_linked(bool linked)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before editing links");
    try {
        const auto ids = selected_layer_nodes();
        if (ids.empty() || (linked && ids.size() < 2)) return fail("Select at least two layers to link");
        auto relations = draft_.relations;
        bool changed = false;
        // Keep all union-find string views in the unchanged source document or
        // selected ID copies. The edited graph may reallocate during connect.
        std::unordered_map<std::string_view, std::string_view> parent;
        std::unordered_map<std::string_view, std::size_t> weight;
        const auto add = [&](std::string_view id) {
            parent.try_emplace(id, id); weight.try_emplace(id, 1);
        };
        for (const auto& id : ids) add(id);
        for (const auto& edge : draft_.relations.links.edges()) { add(edge.first); add(edge.second); }
        const auto root = [&](std::string_view id) {
            id = parent.find(id)->first; // Canonical view into stable source data.
            while (parent.at(id) != id) id = parent.at(id);
            return id;
        };
        const auto unite = [&](std::string_view a, std::string_view b) {
            a = root(a); b = root(b);
            if (a == b) return false;
            if (weight.at(a) < weight.at(b)) std::swap(a, b);
            parent.at(b) = a; weight.at(a) += weight.at(b); return true;
        };
        for (const auto& edge : draft_.relations.links.edges()) (void)unite(edge.first, edge.second);
        if (linked) {
            // Link only distinct existing components. Otherwise selecting two
            // transitively linked layers would add a redundant history entry.
            for (std::size_t i = 1; i < ids.size(); ++i)
                if (unite(ids.front(), ids[i])) changed |= relations.links.connect(ids.front(), ids[i]);
        } else {
            // Removing an articulation vertex must not separate the other
            // members of its original linked component. Preserve them as one
            // component using only the minimum necessary replacement edges.
            std::unordered_set<std::string_view> selected, affected;
            for (const auto& id : ids) { selected.insert(id); affected.insert(root(id)); }
            std::unordered_map<std::string_view, std::vector<std::string_view>> retained;
            for (const auto& [id, ignored] : parent) {
                (void)ignored;
                const auto component = root(id);
                if (affected.contains(component) && !selected.contains(id)) retained[component].push_back(id);
            }
            const auto edges = relations.links.edges();
            for (const auto& edge : edges)
                if (selected.contains(edge.first) || selected.contains(edge.second))
                    changed |= relations.links.disconnect(edge.first, edge.second);
            if (changed) {
                for (auto& [id, previous] : parent) previous = id;
                for (auto& [id, count] : weight) { (void)id; count = 1; }
                for (const auto& edge : relations.links.edges()) (void)unite(edge.first, edge.second);
                for (auto& [component, members] : retained) {
                    (void)component;
                    std::ranges::sort(members);
                    for (std::size_t i = 1; i < members.size(); ++i)
                        if (unite(members.front(), members[i]))
                            (void)relations.links.connect(std::string(members.front()), std::string(members[i]));
                }
            }
        }
        if (!changed) { error_.clear(); return true; }
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to edit layer links");
    }
}
} // namespace congregation::native

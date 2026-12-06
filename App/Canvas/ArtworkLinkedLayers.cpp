#include "Artwork.h"

#include <algorithm>
#include <new>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;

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
        const bool different = selected_layers() != ordered || selected_ != active || !mask_edit_layer_.empty();
        if (!different) { error_.clear(); return true; }
        auto anchor = active;
        selected_.swap(active); mask_edit_layer_.clear();
        if (ordered.size() > 1) { multi_selected_layers_.swap(ordered); multi_selection_anchor_.swap(anchor); }
        else { multi_selected_layers_.clear(); multi_selection_anchor_.clear(); }
        (void)bind(); error_.clear(); notify_selection(); return true;
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to select layers"); }
}

// Expand all selected components in linear graph time; edge string views are
// borrowed only until the returned document-ordered values have been copied.
std::vector<std::string> Artwork::linked_transform_layers() const
{
    const auto selected = selected_layers();
    std::unordered_map<std::string_view, std::vector<std::string_view>> neighbors;
    for (const auto& edge : draft_.relations.links.edges()) {
        neighbors[edge.first].push_back(edge.second);
        neighbors[edge.second].push_back(edge.first);
    }
    std::vector<std::string_view> pending;
    for (const auto& id : selected) pending.push_back(id);
    std::unordered_set<std::string_view> visited;
    while (!pending.empty()) {
        const auto current = pending.back(); pending.pop_back();
        if (!visited.insert(current).second) continue;
        if (const auto found = neighbors.find(current); found != neighbors.end())
            pending.insert(pending.end(), found->second.begin(), found->second.end());
    }
    std::vector<std::string> result; result.reserve(visited.size());
    for (const auto& layer : draft_.layers) {
        const auto& id = layerProperties(layer).id;
        if (visited.contains(id)) result.push_back(id);
    }
    return result;
}

bool Artwork::select_linked_layers()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before selecting linked layers");
    try {
        auto ids = linked_transform_layers();
        if (ids.empty()) return fail("Select a layer first");
        return select_layers(std::move(ids), selected_);
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to select linked layers"); }
}

// Publish a validated copy through DocumentEditor so lock checks and durable
// history remain identical to all other relationship edits. Empty or repeated
// operations do not create history entries.
bool Artwork::set_selected_layers_linked(bool linked)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before editing links");
    try {
        const auto ids = selected_layers();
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

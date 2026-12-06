#include "LayerGroupProjection.h"
#include <iiSharedCanvas>
#include <algorithm>
#include <cstddef>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
namespace {
// Twice the layer index reserves the following rank for an empty group placed
// directly above that layer. Negative rank is an unanchored empty group.
struct Child final { std::size_t index; std::ptrdiff_t rank; bool group; };
}

std::vector<LayerGroupRow> project_layer_group_rows(
    const iiSharedCanvas::Document& document, std::span<const std::string> collapsed)
{
    const auto& tree = document.relations.groups;
    const auto& groups = tree.groups();
    const auto root = groups.size();
    std::unordered_map<std::string, std::size_t> index;
    index.reserve(groups.size());
    for (std::size_t i = 0; i < groups.size(); ++i) index.emplace(groups[i].id, i);
    const auto group_index = [&](std::string_view id) {
        const auto found = index.find(std::string(id));
        return found == index.end() ? root : found->second;
    };

    // Rank is propagated up each valid ancestor chain, without retaining the
    // input. Bounds also prevent a malformed chain from looping indefinitely.
    std::vector<std::ptrdiff_t> ranks(groups.size(), -1);
    std::unordered_map<std::string, std::size_t> layer_indices;
    layer_indices.reserve(document.layers.size());
    for (std::size_t layer = 0; layer < document.layers.size(); ++layer) {
        const auto& layer_id = iiSharedCanvas::layerProperties(document.layers[layer]).id;
        layer_indices.emplace(layer_id, layer);
        auto current = group_index(tree.groupOf(layer_id));
        for (std::size_t steps = 0; current != root && steps < groups.size(); ++steps) {
            ranks[current] = std::max(ranks[current], static_cast<std::ptrdiff_t>(layer) * 2);
            current = group_index(groups[current].parentId);
        }
    }
    // An anchor is presentation-only and applies solely while the group has
    // no drawable descendants. Membership remains the authoritative stack
    // position once real children are added. Ignore malformed borrowed data.
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (ranks[i] >= 0 || groups[i].emptyAboveLayerId.empty()) continue;
        const auto found = layer_indices.find(groups[i].emptyAboveLayerId);
        if (found != layer_indices.end() && tree.groupOf(groups[i].emptyAboveLayerId) == groups[i].parentId)
            ranks[i] = static_cast<std::ptrdiff_t>(found->second) * 2 + 1;
    }
    std::vector<std::vector<Child>> children(groups.size() + 1);
    for (std::size_t i = 0; i < groups.size(); ++i)
        children[group_index(groups[i].parentId)].push_back({i, ranks[i], true});
    for (std::size_t i = 0; i < document.layers.size(); ++i)
        children[group_index(tree.groupOf(iiSharedCanvas::layerProperties(document.layers[i]).id))]
            .push_back({i, static_cast<std::ptrdiff_t>(i) * 2, false});
    for (auto& siblings : children)
        std::stable_sort(siblings.begin(), siblings.end(), [](const Child& a, const Child& b) {
            return a.rank > b.rank;
        });

    const std::unordered_set<std::string> closed(collapsed.begin(), collapsed.end());
    struct Cursor { std::size_t owner, next; };
    std::vector<Cursor> pending{{root, 0}};
    std::vector<LayerGroupRow> result;
    result.reserve(document.layers.size() + groups.size());
    while (!pending.empty()) {
        auto& cursor = pending.back();
        if (cursor.next == children[cursor.owner].size()) { pending.pop_back(); continue; }
        const auto child = children[cursor.owner][cursor.next++];
        const auto depth = pending.size() - 1;
        if (child.group) {
            const auto& group = groups[child.index];
            result.push_back({group.id, group.parentId, depth, true});
            if (!closed.contains(group.id) && pending.size() <= groups.size())
                pending.push_back({child.index, 0});
        } else {
            const auto& properties = iiSharedCanvas::layerProperties(document.layers[child.index]);
            result.push_back({properties.id, std::string(tree.groupOf(properties.id)), depth, false});
        }
    }
    return result;
}

std::vector<std::string> descendant_layer_ids(const iiSharedCanvas::Document& document,
                                               std::string_view group_id)
{
    const auto& tree = document.relations.groups;
    std::vector<std::string> result;
    if (!tree.find(group_id)) return result;
    for (auto layer = document.layers.rbegin(); layer != document.layers.rend(); ++layer) {
        const auto& id = iiSharedCanvas::layerProperties(*layer).id;
        if (tree.descendsFrom(tree.groupOf(id), group_id)) result.push_back(id);
    }
    return result;
}
} // namespace congregation::native

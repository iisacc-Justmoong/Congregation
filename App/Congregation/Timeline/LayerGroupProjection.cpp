#include "LayerGroupProjection.h"
#include <iiSharedCanvas>
#include <algorithm>
#include <cstddef>
#include <unordered_set>

namespace congregation::native {
std::vector<LayerGroupRow> project_layer_group_rows(
    const iiSharedCanvas::Document& document, std::span<const std::string> collapsed)
{
    const auto& tree = document.relations.groups;
    const std::unordered_set<std::string> closed(collapsed.begin(), collapsed.end());
    struct Cursor { std::string owner;std::vector<std::string> children;std::size_t remaining; };
    auto root=iiSharedCanvas::layerGroupChildren(document,{});
    std::vector<Cursor> pending;
    pending.push_back({{},std::move(root),0});
    pending.back().remaining=pending.back().children.size();
    std::vector<LayerGroupRow> result;
    result.reserve(document.layers.size() + tree.groups().size());
    while (!pending.empty()) {
        auto& cursor = pending.back();
        if (!cursor.remaining) { pending.pop_back(); continue; }
        auto id=cursor.children[--cursor.remaining];
        const auto depth = pending.size() - 1;
        if (const auto* group=tree.find(id)) {
            result.push_back({id,group->parentId,depth,true});
            if (!closed.contains(id) && pending.size()<=tree.groups().size()) {
                auto children=iiSharedCanvas::layerGroupChildren(document,id);
                const auto count=children.size();
                pending.push_back({std::move(id),std::move(children),count});
            }
        } else {
            result.push_back({id,std::string(tree.groupOf(id)),depth,false});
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

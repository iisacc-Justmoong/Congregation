#pragma once

#include <iiSharedCanvas>
#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>

namespace congregation::native {
// Detached menu state derived from the caller-owned document and selection.
// This query retains no data, mutates nothing, and may allocate for traversal.
struct LayerLinkMenuState final {
    bool enabled = false;
    bool unlink = false;
    bool selectable = false;
    friend bool operator==(const LayerLinkMenuState&, const LayerLinkMenuState&) = default;
};

[[nodiscard]] inline LayerLinkMenuState layer_link_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected)
{
    if (selected.empty()) return {};
    std::unordered_set<std::string_view> document_ids;
    for (const auto& layer : document.layers) document_ids.insert(iiSharedCanvas::layerProperties(layer).id);
    for (const auto& group : document.relations.groups.groups()) document_ids.insert(group.id);
    if (std::ranges::any_of(selected, [&](const auto& id) { return !document_ids.contains(id); })) return {};
    const auto first = document.relations.links.component(selected.front());
    std::unordered_set<std::string_view> component(first.begin(), first.end());
    const bool together = std::ranges::all_of(selected, [&](const auto& id) {
        return component.contains(id);
    });
    std::unordered_set<std::string_view> ids;
    for (const auto& id : selected) ids.insert(id);
    const bool has_link = std::ranges::any_of(document.relations.links.edges(), [&](const auto& edge) {
        return ids.contains(edge.first) || ids.contains(edge.second);
    });
    return {selected.size() > 1 || has_link,
            selected.size() == 1 ? has_link : together,
            has_link};
}
} // namespace congregation::native

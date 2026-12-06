#pragma once
#include "Canvas/LayerGrouping.h"
#include <iiSharedCanvas>
#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {
// Caller-owned deterministic defaults; the application may replace this
// policy without changing the grouping planner or the document's authority.
struct LayerGroupIdentity final { std::string id, name; };

// Find an identity and display name unused by the supplied document. The
// result owns both strings; this pure query does not acquire a system UUID,
// alter the document, or retain any input. The caller serializes access.
[[nodiscard]] inline LayerGroupIdentity next_layer_group_identity(const iiSharedCanvas::Document& document)
{
    for (std::size_t n = 1; ; ++n) {
        const auto suffix = std::to_string(n);
        const auto id = "group-" + suffix;
        const auto name = "Group " + suffix;
        if (!iiSharedCanvas::findLayer(document, id) && !iiSharedCanvas::findAudioTrack(document, id) &&
            !document.relations.groups.find(id) &&
            std::ranges::none_of(document.relations.groups.groups(), [&](const auto& group) { return group.name == name; }))
            return {id, name};
    }
}

// Detached menu state for the exact selection the application owns.
struct LayerGroupMenuState final {
    bool group = false, ungroup = false;
    friend bool operator==(const LayerGroupMenuState&, const LayerGroupMenuState&) = default;
};

// Use the same validation as publication so menus do not advertise commands
// whose group scope, locks or clipping cannot currently be preserved. This
// read-only owner-thread query returns no references to the borrowed document.
[[nodiscard]] inline LayerGroupMenuState layer_group_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected,
    std::string_view selected_group, bool mask_selected)
{
    if (mask_selected) return {};
    if (!selected_group.empty()) return {false, bool(plan_layer_ungroup(document, selected_group))};
    if (selected.empty()) return {};
    const auto identity = next_layer_group_identity(document);
    return {bool(plan_layer_group(document, selected, identity.id, identity.name)), false};
}
} // namespace congregation::native

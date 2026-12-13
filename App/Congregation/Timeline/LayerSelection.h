#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace congregation::native {
// Caller-owned snapshots of visible rows and current selection. Shift selects
// a visible range; toggle represents Command on macOS or Control elsewhere.
struct LayerSelectionRequest final {
    std::vector<std::string> visible, selected;
    std::string active, anchor, clicked;
    bool shift = false, toggle = false;
};
struct LayerSelectionPlan final {
    std::vector<std::string> ids;
    std::string active, anchor;
};

// A detached owner-thread policy: it neither reads nor mutates the document,
// timeline, or widgets. Invalid/ambiguous row identities produce no plan.
[[nodiscard]] inline std::optional<LayerSelectionPlan>
plan_layer_selection(const LayerSelectionRequest& request)
{
    std::unordered_set<std::string> seen;
    for (const auto& id : request.visible)
        if (id.empty() || !seen.insert(id).second) return std::nullopt;
    const auto clicked = std::ranges::find(request.visible, request.clicked);
    if (clicked == request.visible.end()) return std::nullopt;
    seen.clear();
    for (const auto& id : request.selected)
        if (id.empty() || !seen.insert(id).second) return std::nullopt;
    if (!request.active.empty() && !seen.contains(request.active)) return std::nullopt;

    LayerSelectionPlan plan{request.selected, request.active, request.anchor};
    if (request.shift) {
        auto anchor = std::ranges::find(request.visible, request.anchor);
        if (anchor == request.visible.end()) anchor = std::ranges::find(request.visible, request.active);
        if (anchor == request.visible.end()) anchor = clicked;
        if (!request.toggle) plan.ids.clear();
        const auto begin = std::min(anchor, clicked), end = std::max(anchor, clicked);
        for (auto at = begin; at != end + 1; ++at)
            if (std::ranges::find(plan.ids, *at) == plan.ids.end()) plan.ids.push_back(*at);
        plan.active = request.clicked; plan.anchor = *anchor;
    } else if (request.toggle) {
        const auto found = std::ranges::find(plan.ids, request.clicked);
        if (found == plan.ids.end()) { plan.ids.push_back(request.clicked); plan.active = request.clicked; }
        else {
            plan.ids.erase(found);
            if (plan.active == request.clicked) plan.active = plan.ids.empty() ? std::string{} : plan.ids.back();
        }
        plan.anchor = request.clicked;
    } else {
        plan.ids = {request.clicked}; plan.active = plan.anchor = request.clicked;
    }
    return plan;
}
} // namespace congregation::native

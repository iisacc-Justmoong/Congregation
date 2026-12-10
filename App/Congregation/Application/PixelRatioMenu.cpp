#include "PixelRatioMenu.h"
#include <algorithm>
#include <exception>
#include <set>
#include <utility>

namespace congregation::native {
bool update_pixel_ratio_menu(std::vector<ii::gui::AppMenuItem>& menus,
                             const PixelRatioMenuState& state,
                             std::function<void(std::string)> apply,
                             std::function<void(std::size_t)> change_page)
{
    using ii::gui::AppMenuItem;
    const auto view = std::ranges::find(menus, "view", &AppMenuItem::id);
    if (view == menus.end() || !state.numerator || !state.denominator || !state.page_size) return false;
    const auto ratio = std::ranges::find(view->children, "view-pixel-aspect-ratio", &AppMenuItem::id);
    if (ratio == view->children.end() || ratio->children.size() < 4 ||
        ratio->children[0].id != "view-aspect-custom" || ratio->children[1].id != "view-aspect-delete" ||
        ratio->children[2].id != "view-aspect-reset" || !ratio->children[3].separator) return false;
    // iiGUI validates the whole menu tree, including separators. Count the
    // unaffected branches first so an excessive projection is rejected before
    // any existing native or LVUI menu snapshot can be replaced.
    if (state.reserved_menu_items > state.maximum_menu_items) return false;
    const auto capacity = state.maximum_menu_items - state.reserved_menu_items;
    std::size_t base_count = 0;
    const auto count_other = [&](const auto& self, const auto& items) -> bool {
        for (const auto& item : items) {
            if (base_count == std::numeric_limits<std::size_t>::max()) return false;
            ++base_count;
            if (&item != &*ratio && !self(self, item.children)) return false;
        }
        return true;
    };
    if (!count_other(count_other, menus)) return false;
    const auto pages = state.entries.empty() ? 1 : 1 + (state.entries.size() - 1) / state.page_size;
    const auto page = std::min(state.page, pages - 1);
    // Reserve the largest page, not just the current page, so navigation
    // cannot later exceed capacity when the last page has fewer entries.
    const auto rows = std::max<std::size_t>(1, std::min(state.entries.size(), state.page_size));
    const auto navigation = pages > 1 ? 2u : 0u;
    // On a bounded host, reserve a complete future page before a catalog or
    // another dynamic menu grows. If a legacy host is short on slots, remove
    // only decorative separators from unrelated static menus. All commands,
    // callbacks and their order remain intact. Compute this plan before any
    // mutation, so invalid data cannot partly replace the existing tree.
    struct SeparatorRemoval { std::vector<AppMenuItem>* items; std::size_t index; };
    std::vector<SeparatorRemoval> compact;
    auto required = std::size_t{4} + navigation + rows;
    const bool bounded_paging = state.reserved_menu_items &&
        state.page_size != std::numeric_limits<std::size_t>::max();
    if (bounded_paging) {
        if (state.page_size > capacity || capacity - state.page_size < 6) return false;
        required = std::max(required, std::size_t{6} + state.page_size);
    }
    const auto available = base_count < capacity ? capacity - base_count : 0;
    if (base_count > capacity || required > available) {
        const auto overflow = base_count > capacity ? base_count - capacity : 0;
        if (required > std::numeric_limits<std::size_t>::max() - overflow) return false;
        auto missing = overflow + (required > available ? required - available : 0);
        // Walk in reverse and visit nested menus before their parent. Erasing
        // the resulting list in this order keeps every borrowed vector valid.
        // The document separator belongs to a dynamic page and is not décor.
        const auto plan_compaction = [&](const auto& self, std::vector<AppMenuItem>& items) -> void {
            for (auto index=items.size();index>0;--index) {
                auto& item=items[index-1];
                if (item.separator && item.id!="document-window-separator") {
                    compact.push_back({&items,index-1});
                    if (missing) --missing;
                } else {
                    self(self,item.children);
                }
            }
        };
        // Compact each eligible branch once so a later oversized catalog
        // cannot silently remove another separator on every update.
        for (const auto* id : {"sequence", "3d", "filter", "layer", "image", "select", "edit", "file", "window"}) {
            auto menu = std::ranges::find(menus, id, &AppMenuItem::id);
            if (menu == menus.end()) continue;
            plan_compaction(plan_compaction,menu->children);
        }
        if (missing) return false;
    }
    std::set<std::string> identities, names, menu_ids{"view-aspect-custom", "view-aspect-delete", "view-aspect-reset",
                                                     "view-aspect-previous", "view-aspect-next", "view-aspect-empty"};
    for (std::size_t index = 0; index < state.entries.size(); ++index) {
        const auto& entry = state.entries[index];
        const auto menu_id = entry.builtin ? entry.id : "view-aspect-user-" + std::to_string(index);
        if (entry.id.empty() || entry.name.empty() || !entry.numerator || !entry.denominator ||
            !identities.insert(entry.id).second || !names.insert(entry.name).second ||
            !menu_ids.insert(menu_id).second) return false;
    }

    // Build every row before replacing the old projection. Callbacks own only
    // copied identifiers; the application revalidates them before applying.
    std::vector<AppMenuItem> next(ratio->children.begin(), ratio->children.begin() + 4);
    next[0].enabled = state.can_edit;
    next[1].enabled = state.can_edit && !state.entries.empty();
    next[2].enabled = state.can_edit;
    const auto first = page * state.page_size;
    const auto end = first + std::min(state.page_size, state.entries.size() - first);
    for (std::size_t index = first; index < end; ++index) {
        const auto& entry = state.entries[index];
        AppMenuItem row{.id = entry.builtin ? entry.id : "view-aspect-user-" + std::to_string(index),
                        .title = entry.name, .enabled = state.can_apply && bool(apply),
                        .checked = std::uint64_t(entry.numerator) * state.denominator ==
                                   std::uint64_t(state.numerator) * entry.denominator};
        row.triggered = [callback = apply, identity = entry.id] { if (callback) callback(identity); };
        next.push_back(std::move(row));
    }
    if (state.entries.empty()) next.push_back({.id = "view-aspect-empty", .title = "No Pixel Aspect Ratios", .enabled = false});
    if (pages > 1) {
        AppMenuItem previous{.id = "view-aspect-previous", .title = "Previous Pixel Ratios",
                             .enabled = page > 0 && bool(change_page)};
        previous.triggered = [callback = change_page, page] { if (callback && page > 0) callback(page - 1); };
        next.push_back(std::move(previous));
        AppMenuItem following{.id = "view-aspect-next", .title = "Next Pixel Ratios",
                              .enabled = page + 1 < pages && bool(change_page)};
        following.triggered = [callback = change_page, page, pages] {
            if (callback && page + 1 < pages) callback(page + 1);
        };
        next.push_back(std::move(following));
    }
    // Each list is collected back-to-front, and none is the View menu that
    // owns ratio. Erasing these rows therefore preserves the ratio reference.
    for (const auto& removal : compact)
        removal.items->erase(removal.items->begin() + static_cast<std::ptrdiff_t>(removal.index));
    ratio->children.swap(next);
    return true;
}

std::expected<void, std::string>
preflight_pixel_ratio_menu_change(const std::vector<ii::gui::AppMenuItem>& menus,
                                  const PixelRatioMenuState& state,
                                  const std::vector<PixelRatioEntry>& defaults,
                                  const PixelRatioRequest& request)
{
    try {
        auto next = execute_pixel_ratio_catalog(state.entries, defaults, request);
        if (!next) return std::unexpected(next.error());
        auto projected_state = state;
        projected_state.entries = std::move(*next);
        auto projected_menu = menus;
        if (!update_pixel_ratio_menu(projected_menu, projected_state, [](std::string) {}))
            return std::unexpected("The pixel ratio list would exceed the native menu capacity");
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

#include <Application/AppMenu.h>
#include <Application/DocumentMenu.h>
#include <Application/PixelRatioMenu.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace {
struct LegacyMenuItem {};
struct ExpandedMenuItem { static constexpr std::size_t maximum_tree_items = 4096; };
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem& child(ii::gui::AppMenuItem& parent, const std::string& id) {
    const auto found = std::ranges::find(parent.children, id, &ii::gui::AppMenuItem::id);
    if (found == parent.children.end()) throw std::runtime_error("menu item missing: " + id);
    return *found;
}
}
int main() try {
    using congregation::ui::Action;
    check(native_menu_capacity<LegacyMenuItem>() == 512 && native_menu_capacity<ExpandedMenuItem>() == 4096,
          "the menu did not use the SDK capacity or retain the legacy fallback");
    check(PixelRatioMenuState{}.maximum_menu_items == native_menu_capacity<ii::gui::AppMenuItem>(),
          "the active SDK's menu capacity was not selected by default");
    std::cout << "NATIVE_MENU_CAPACITY=" << PixelRatioMenuState{}.maximum_menu_items << '\n';
    for (const auto platform : {ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action action = Action::undo;
        auto menus = application_menu([&](Action value) { action = value; }, platform);
        auto& view = *std::ranges::find(menus, "view", &ii::gui::AppMenuItem::id);
        auto& ratios = child(view, "view-pixel-aspect-ratio");
        PixelRatioMenuState state{{{"view-aspect-square", "Square", 1, 1, true},
                                   {"custom-id", "작업용", 5, 4, false}}, 10, 8, true, true};
        state.maximum_menu_items = 512;
        std::string selected;
        const auto apply = [&](std::string id) { selected = std::move(id); };
        check(update_pixel_ratio_menu(menus, state, apply), "cannot project pixel ratio menu");
        PixelRatioRequest candidate{PixelRatioOperation::define, "next-id", "Next", "2"};
        check(bool(preflight_pixel_ratio_menu_change(menus, state, {state.entries.front()}, candidate)),
              "a valid catalog change was rejected before writing settings");
        check(ratios.children.size() == 6 && child(ratios, "view-aspect-custom").enabled &&
              child(ratios, "view-aspect-delete").enabled && child(ratios, "view-aspect-reset").enabled &&
              !ratios.children[4].checked && ratios.children[5].checked,
              "ratio commands, ordering or equivalent selected value are wrong");
        child(ratios, "view-aspect-custom").triggered();
        check(action == Action::pixel_aspect_custom, "custom command did not dispatch");
        ratios.children[5].triggered();
        check(selected == "custom-id", "the ratio callback did not retain its own identity");
        check(update_pixel_ratio_menu(menus, state, apply) && ratios.children.size() == 6,
              "rebuilding duplicated ratio menu rows");
        state.can_apply = state.can_edit = false;
        check(update_pixel_ratio_menu(menus, state, apply) && !ratios.children[5].enabled &&
              !child(ratios, "view-aspect-delete").enabled && !child(ratios, "view-aspect-reset").enabled,
              "an unavailable owner left ratio actions enabled");
        auto invalid = state; invalid.entries.push_back(invalid.entries.front());
        check(!update_pixel_ratio_menu(menus, invalid, apply) && ratios.children.size() == 6 &&
              !ratios.children[5].enabled, "invalid data partially replaced the menu");
        state.entries.clear(); state.can_apply = state.can_edit = true;
        check(update_pixel_ratio_menu(menus, state, apply) && ratios.children.size() == 5 &&
              !ratios.children.back().enabled && !child(ratios, "view-aspect-delete").enabled,
              "an empty catalog did not show an inactive placeholder");
        const auto count_items = [](const auto& self, const auto& items) -> std::size_t {
            std::size_t count = 0;
            for (const auto& item : items) count += 1 + self(self, item.children);
            return count;
        };
        const auto baseline = count_items(count_items, menus) - 1; // remove the empty placeholder
        check(baseline < 512, "the standard menu already exceeds the native host limit");
        const auto room = 512 - baseline;
        for (std::size_t index = 0; index < room; ++index)
            state.entries.push_back({"id-" + std::to_string(index), "Ratio " + std::to_string(index), 1, 1, false});
        check(update_pixel_ratio_menu(menus, state, apply) && count_items(count_items, menus) == 512,
              "a catalog within the native menu capacity was rejected");
        state.entries.push_back({"one-too-many", "One too many", 1, 1, false});
        check(!update_pixel_ratio_menu(menus, state, apply) && count_items(count_items, menus) == 512,
              "an oversized catalog replaced a valid native menu");
        state.entries.pop_back();
        candidate = {PixelRatioOperation::define, "extra", "Extra", "2"};
        check(!preflight_pixel_ratio_menu_change(menus, state, {}, candidate) && count_items(count_items, menus) == 512,
              "a change exceeding native menu capacity was authorized");
        state.reserved_menu_items = 1;
        check(!update_pixel_ratio_menu(menus, state, apply) && count_items(count_items, menus) == 512,
              "the ratio projection consumed reserved document menu capacity");

        // Reserve the largest possible document/recent projection before a
        // custom ratio is saved, then actually grow both lists to that limit.
        auto combined = application_menu([](Action) {}, platform);
        // A capacity-constrained host may compact decorative separators, but
        // it must retain every command and submenu outside the dynamic list.
        const auto fixed_ids = [](const auto& self, const auto& items, std::vector<std::string>& ids) -> void {
            for (const auto& item : items) {
                if (item.separator) continue;
                ids.push_back(item.id);
                if (item.id != "view-pixel-aspect-ratio") self(self, item.children, ids);
            }
        };
        std::vector<std::string> original_ids;
        fixed_ids(fixed_ids, combined, original_ids);
        auto reserve = document_menu_reserved_capacity(combined);
        check(bool(reserve), "cannot find the dynamic document menu containers");
        PixelRatioMenuState bounded{{}, 1, 1, true, true};
        bounded.maximum_menu_items = 512;
        bounded.reserved_menu_items = *reserve;
        bounded.page_size = 8;
        check(update_pixel_ratio_menu(combined, bounded, apply), "cannot project an empty bounded catalog");
        const auto fixed = count_items(count_items, combined) - 1;
        check(fixed + *reserve < 512, "the standard menu leaves no space for ratio rows");
        for (std::size_t index = 0; index < 25; ++index)
            bounded.entries.push_back({"saved-" + std::to_string(index), "Saved " + std::to_string(index), 1, 1, false});
        std::size_t requested_ratio_page = 99;
        auto change_ratio_page = [&](std::size_t page) { requested_ratio_page = page; };
        check(update_pixel_ratio_menu(combined, bounded, apply, change_ratio_page) &&
              count_items(count_items, combined) + *reserve <= 512,
              "a large ratio catalog did not fit a bounded menu page");
        std::vector<std::string> retained_ids;
        fixed_ids(fixed_ids, combined, retained_ids);
        check(retained_ids == original_ids, "capacity compaction changed a non-ratio command or submenu");
        auto& combined_view = *std::ranges::find(combined, "view", &ii::gui::AppMenuItem::id);
        auto& combined_ratios = child(combined_view, "view-pixel-aspect-ratio");
        check(child(combined_ratios, "view-aspect-next").enabled &&
              !child(combined_ratios, "view-aspect-previous").enabled, "ratio navigation was not exposed");
        child(combined_ratios, "view-aspect-next").triggered();
        check(requested_ratio_page == 1, "the next ratio page was not requested");
        bounded.page = requested_ratio_page;
        check(update_pixel_ratio_menu(combined, bounded, apply, change_ratio_page), "cannot project ratio page two");
        child(combined_ratios, "view-aspect-user-8").triggered();
        check(selected == "saved-8", "a paged ratio row lost its identity");
        bounded.page = 100;
        check(update_pixel_ratio_menu(combined, bounded, apply, change_ratio_page) &&
              child(combined_ratios, "view-aspect-user-24").title == "Saved 24" &&
              !child(combined_ratios, "view-aspect-next").enabled,
              "a stale ratio page was not clamped to the final page");
        const PixelRatioRequest overflow{PixelRatioOperation::define, "overflow", "Overflow", "2"};
        check(bool(preflight_pixel_ratio_menu_change(combined, bounded, {}, overflow)),
              "a valid additional preset could not use another menu page");
        DocumentMenuState documents;
        for (unsigned index = 0; index < 20; ++index) documents.recent.push_back("/recent-" + std::to_string(index));
        for (unsigned index = 0; index < 70; ++index)
            documents.documents.push_back({"document-" + std::to_string(index), "Document " + std::to_string(index), index == 0});
        documents.document_page = 1;
        check(update_document_menu(combined, documents, [](std::string) {}, [](std::string) {},
                                   [](std::size_t) {}, [](std::size_t) {}) &&
              count_items(count_items, combined) <= 512 && document_menu_reserved_capacity(combined) == 0,
              "document growth exceeded the reserved native menu capacity");
    }
    std::cout << "PIXEL_RATIO_MENU_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

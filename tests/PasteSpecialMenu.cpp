#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* found = find(item.children, id)) return found;
    }
    return nullptr;
}
}

// Every desktop menu projects the same detached availability and dispatches
// only the requested operation; unavailable commands retain no callback.
int main() {
    for (auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                    ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action received = Action::quit;
        auto dispatch = [&](Action value) { received = value; };
        auto menu = application_menu(dispatch, platform);
        configure_paste_special_menu(menu, dispatch, true, true);
        for (const auto& [id, action] : std::array{
                 std::pair{"copy", Action::copy}, std::pair{"copy-merged", Action::copy_merged}}) {
            auto* entry = find(menu, id);
            check(entry && entry->enabled && entry->triggered, "A copy entry is unavailable");
            received = Action::quit;
            entry->triggered();
            check(received == action && menu_action_respects_text_focus(action),
                  "Copy and Copy Merged did not retain distinct, focus-aware routes");
        }
        for (const auto& [id, action] : std::array{
                 std::pair{"paste-in-place", Action::paste_in_place},
                 std::pair{"paste-into", Action::paste_into},
                 std::pair{"paste-outside", Action::paste_outside}}) {
            auto* entry = find(menu, id);
            check(entry && entry->enabled && entry->triggered, "A paste-special entry is unavailable");
            received = Action::quit;
            entry->triggered();
            check(received == action, "The menu dispatched the wrong paste operation");
            check(menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),
                  "Paste special ignored text focus or quick-mask state");
        }
        configure_paste_special_menu(menu, dispatch, true, false);
        check(find(menu,"paste-in-place")->enabled && !find(menu,"paste-into")->enabled &&
              !find(menu,"paste-outside")->enabled, "Selection-only operations stayed enabled");
        configure_paste_special_menu(menu, dispatch, false, false);
        for (auto id : {"paste-in-place", "paste-into", "paste-outside"}) {
            auto* entry = find(menu,id);
            check(entry && !entry->enabled && !entry->triggered, "An unavailable entry retained authority");
        }
    }
}

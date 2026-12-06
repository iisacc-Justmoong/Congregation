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

// The same explicit command route applies to native and compact desktop
// menus; the owner alone supplies document availability and the callback.
int main() {
    for (auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                    ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action received = Action::quit;
        auto dispatch = [&](Action value) { received = value; };
        auto menu = application_menu(dispatch, platform);
        configure_immediate_adjustments_menu(menu, dispatch, true);
        for (const auto& [id, action] : std::array{
                 std::pair{"image-adjust-invert", Action::image_adjust_invert},
                 std::pair{"image-adjust-desaturate", Action::image_adjust_desaturate}}) {
            auto* entry = find(menu, id);
            check(entry && entry->enabled && entry->triggered && entry->shortcut,
                  "An immediate image adjustment is unavailable");
            received = Action::quit; entry->triggered();
            check(received == action && menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),
                  "An image adjustment dispatched incorrectly or ignored editing focus");
        }
        check(find(menu, "image-adjust-invert")->shortcut->key == "i" &&
              !find(menu, "image-adjust-invert")->shortcut->shift &&
              find(menu, "image-adjust-desaturate")->shortcut->key == "u" &&
              find(menu, "image-adjust-desaturate")->shortcut->shift,
              "Image adjustment shortcuts differ from their desktop contract");
        configure_immediate_adjustments_menu(menu, dispatch, false);
        for (auto id : {"image-adjust-invert", "image-adjust-desaturate"}) {
            const auto* entry = find(menu,id);
            check(entry && !entry->enabled && !entry->triggered, "An unavailable adjustment retained authority");
        }
    }
}

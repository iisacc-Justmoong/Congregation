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
        if (auto* child = find(item.children, id)) return child;
    }
    return nullptr;
}
}
// An unconfigured menu keeps the existing public contract. The document owner
// can independently and repeatedly bind the real commands on every backend.
int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                         ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action received = Action::quit;
        auto dispatch = [&](Action action) { received = action; };
        auto menu = application_menu(dispatch, platform);
        check(find(menu,"paste-special-unavailable") && find(menu,"matting-unavailable"),
              "An unconfigured submenu lost its placeholder");
        find(menu,"copy-merged")->triggered();
        check(received == Action::copy, "The unconfigured menu changed its legacy dispatch contract");
        configure_defringe_menu(menu, dispatch, true);
        configure_remove_matte_menu(menu, dispatch, false);
        check(!find(menu,"matting-unavailable") && find(menu,"defringe")->enabled &&
              !find(menu,"remove-black-matte")->enabled && !find(menu,"remove-white-matte")->enabled,
              "Matting commands did not bind independently in reverse order");
        configure_remove_matte_menu(menu, dispatch, true);
        configure_defringe_menu(menu, dispatch, false);
        check(!find(menu,"defringe")->enabled && find(menu,"remove-black-matte")->enabled &&
              find(menu,"remove-white-matte")->enabled && find(menu,"matting")->children.size() == 3,
              "Repeated Matting configuration lost or duplicated a command");
        received = Action::quit; find(menu,"remove-black-matte")->triggered();
        check(received == Action::remove_black_matte, "The matte command dispatched incorrectly");
        configure_paste_special_menu(menu, dispatch, true, true);
        check(!find(menu,"paste-special-unavailable") && find(menu,"paste-special")->children.size() == 3,
              "Paste Special did not acquire its commands");
        received = Action::quit; find(menu,"copy-merged")->triggered();
        check(received == Action::copy_merged, "The configured merged copy did not reach its separate operation");
        received = Action::quit; find(menu,"paste-into")->triggered();
        check(received == Action::paste_into, "Paste Into dispatched incorrectly");
        configure_paste_special_menu(menu, dispatch, true, false);
        check(find(menu,"paste-special")->children.size() == 3 && find(menu,"paste-in-place")->enabled &&
              !find(menu,"paste-into")->enabled && !find(menu,"paste-outside")->enabled,
              "A repeated Paste Special update did not respect selection state");
        configure_paste_special_menu(menu, dispatch, false, false);
        check(!find(menu,"copy-merged")->enabled && !find(menu,"copy-merged")->triggered,
              "An unavailable merged copy retained execution authority");
    }
}

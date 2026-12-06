#include <Application/AppMenu.h>
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) { if (item.id == id) return &item; if (auto* nested = find(item.children, id)) return nested; }
    return nullptr;
}
}
int main() try {
    check(static_cast<int>(Action::remove_black_matte) == static_cast<int>(Action::cancel_purge_all) + 1 &&
          static_cast<int>(Action::remove_white_matte) == static_cast<int>(Action::remove_black_matte) + 1,
          "matte removal changed existing platform command identities");
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int black = 0, white = 0;
        const auto dispatch = [&](Action action) {
            if (action == Action::remove_black_matte) ++black;
            else if (action == Action::remove_white_matte) ++white;
            else throw std::runtime_error("wrong matte action");
        };
        auto menu = application_menu(dispatch, platform);
        configure_remove_matte_menu(menu, dispatch, true);
        auto* dark = find(menu, "remove-black-matte"); auto* light = find(menu, "remove-white-matte");
        auto* defringe = find(menu, "defringe");
        check(dark && dark->enabled && dark->triggered && light && light->enabled && light->triggered &&
              defringe && !defringe->enabled && !defringe->triggered,
              "matte commands did not activate independently of Defringe");
        dark->triggered(); light->triggered();
        check(black == 1 && white == 1, "matte command reached the wrong action");
        configure_remove_matte_menu(menu, dispatch, false);
        dark = find(menu, "remove-black-matte"); light = find(menu, "remove-white-matte");
        check(dark && !dark->enabled && !dark->triggered && light && !light->enabled && !light->triggered,
              "disabled matte menu retained a callback");
    }
    check(menu_action_respects_text_focus(Action::remove_black_matte) &&
          menu_action_respects_text_focus(Action::remove_white_matte) &&
          !quick_mask_allows_action(Action::remove_black_matte) && !quick_mask_allows_action(Action::remove_white_matte),
          "matte commands ignored active text or quick-mask input");
    std::cout << "REMOVE_MATTE_MENU_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

#include <Application/AppMenu.h>
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) { if (item.id == id) return &item; if (auto* nested = find(item.children, id)) return nested; }
    return nullptr;
}
}
int main() try {
    require(static_cast<int>(Action::purge_all) == static_cast<int>(Action::purge_clipboard) + 1,
            "Purge All changed an existing native command identity");
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int all = 0, clipboard = 0, video = 0, histories = 0;
        const auto dispatch = [&](Action action) {
            if (action == Action::purge_all) ++all;
            else if (action == Action::purge_clipboard) ++clipboard;
            else if (action == Action::purge_video_cache) ++video;
            else if (action == Action::purge_histories) ++histories;
            else throw std::runtime_error("Unexpected purge action");
        };
        auto menu = application_menu(dispatch, platform);
        configure_purge_clipboard_menu(menu, dispatch, true);
        configure_purge_video_cache_menu(menu, dispatch, true);
        configure_purge_all_menu(menu, dispatch, true);
        auto* item = find(menu, "purge-all"); auto* clip = find(menu, "purge-clipboard");
        auto* frame = find(menu, "purge-video-cache"); auto* undo = find(menu, "purge-undo");
        require(item && item->enabled && item->triggered && clip && clip->enabled && clip->triggered &&
                frame && frame->enabled && frame->triggered && undo && undo->enabled && undo->triggered,
                "Purge All did not activate alongside the other purge commands");
        item->triggered(); clip->triggered(); frame->triggered(); undo->triggered();
        require(all == 1 && clipboard == 1 && video == 1 && histories == 1,
                "A purge item reached the wrong owner action");
        configure_purge_all_menu(menu, dispatch, false);
        item = find(menu, "purge-all"); clip = find(menu, "purge-clipboard");
        require(item && !item->enabled && !item->triggered && clip && clip->enabled && clip->triggered,
                "Disabling Purge All changed a sibling or retained a callback");
    }
    require(menu_action_respects_text_focus(Action::purge_all) && !quick_mask_allows_action(Action::purge_all),
            "Purge All must respect active text and mask input");
    std::cout << "PURGE_ALL_MENU_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

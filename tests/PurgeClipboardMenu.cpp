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
    require(static_cast<int>(Action::purge_clipboard) == static_cast<int>(Action::rasterize_vector_mask) + 1,
            "Clipboard purge changed an existing native command identity");
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int clipboard = 0, video = 0;
        const auto dispatch = [&](Action action) {
            if (action == Action::purge_clipboard) ++clipboard;
            else if (action == Action::purge_video_cache) ++video;
            else throw std::runtime_error("Unexpected purge action");
        };
        auto menu = application_menu(dispatch, platform);
        configure_purge_video_cache_menu(menu, dispatch, true);
        configure_purge_clipboard_menu(menu, dispatch, true);
        auto* item = find(menu, "purge-clipboard"); auto* other = find(menu, "purge-video-cache");
        require(item && item->enabled && item->triggered && other && other->enabled && other->triggered,
                "Clipboard purge did not preserve the video-cache menu");
        item->triggered(); other->triggered();
        require(clipboard == 1 && video == 1, "A purge item reached the wrong owner action");
        configure_purge_clipboard_menu(menu, dispatch, false);
        item = find(menu, "purge-clipboard"); other = find(menu, "purge-video-cache");
        require(item && !item->enabled && !item->triggered && other && other->enabled && other->triggered,
                "Disabling clipboard purge changed a sibling or retained a callback");
    }
    require(!menu_action_respects_text_focus(Action::purge_clipboard) &&
            quick_mask_allows_action(Action::purge_clipboard),
            "Clipboard purge should remain available while editing");
    std::cout << "PURGE_CLIPBOARD_MENU_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

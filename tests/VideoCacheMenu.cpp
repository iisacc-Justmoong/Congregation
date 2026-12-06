#include <Application/AppMenu.h>
#include <array>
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
int main() {
    require(static_cast<int>(Action::confirm_purge_histories) == static_cast<int>(Action::purge_histories) + 1,
            "A new action changed an existing native command identity");
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int calls = 0;
        auto dispatch = [&](Action action) { require(action == Action::purge_video_cache, "Wrong video-cache action"); ++calls; };
        auto menu = application_menu(dispatch, platform); auto* item = find(menu, "purge-video-cache");
        require(item && !item->enabled, "Unconfigured video-cache command must be unavailable");
        configure_purge_video_cache_menu(menu, dispatch, true);
        require(item->enabled && bool(item->triggered), "Video-cache command is unavailable");
        item->triggered(); require(calls == 1, "Video-cache command did not reach its owner");
        configure_purge_video_cache_menu(menu, dispatch, false);
        require(!item->enabled && !item->triggered, "An unavailable command retained dispatch authority");
    }
    require(menu_action_respects_text_focus(Action::purge_video_cache) &&
            !quick_mask_allows_action(Action::purge_video_cache), "Text or quick-mask ownership was ignored");
}

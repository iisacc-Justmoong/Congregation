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
    for (auto& item : items) { if (item.id == id) return &item; if (auto* found = find(item.children, id)) return found; }
    return nullptr;
}
}
int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int videos = 0, shapes = 0;
        auto dispatch = [&](Action action) {
            if (action == Action::rasterize_video) ++videos;
            else if (action == Action::rasterize_shape) ++shapes;
            else throw std::runtime_error("Unexpected rasterization action");
        };
        auto menu = application_menu(dispatch, platform);
        configure_rasterize_shape_menu(menu, dispatch, true);
        configure_rasterize_video_menu(menu, dispatch, true);
        auto* video = find(menu, "rasterize-video"); auto* shape = find(menu, "rasterize-shape");
        require(video && video->enabled && bool(video->triggered), "Rasterize Video was not enabled");
        require(shape && shape->enabled && bool(shape->triggered), "Adding Video removed Shape");
        video->triggered(); shape->triggered(); require(videos == 1 && shapes == 1, "A submenu reached the wrong action");
        configure_rasterize_shape_menu(menu, dispatch, false);
        video = find(menu, "rasterize-video"); shape = find(menu, "rasterize-shape");
        require(video && video->enabled && bool(video->triggered) && shape && !shape->enabled && !shape->triggered,
                "Refreshing Shape changed Video or retained a disabled callback");
        configure_rasterize_video_menu(menu, dispatch, false);
        video = find(menu, "rasterize-video"); shape = find(menu, "rasterize-shape");
        require(video && !video->enabled && !video->triggered && shape,
                "Disabling Video changed Shape or retained a callback");
    }
    require(menu_action_respects_text_focus(Action::rasterize_video) && !quick_mask_allows_action(Action::rasterize_video),
            "Video rasterization ignored text or quick-mask ownership");
}

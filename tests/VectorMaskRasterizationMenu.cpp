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
    for (auto& item : items) { if (item.id == id) return &item; if (auto* child = find(item.children, id)) return child; }
    return nullptr;
}
}
int main() try {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int masks = 0, shapes = 0, videos = 0;
        const auto dispatch = [&](Action action) {
            if (action == Action::rasterize_vector_mask) ++masks;
            else if (action == Action::rasterize_shape) ++shapes;
            else if (action == Action::rasterize_video) ++videos;
            else throw std::runtime_error("Unexpected rasterize action");
        };
        auto menu = application_menu(dispatch, platform);
        configure_rasterize_shape_menu(menu, dispatch, true);
        configure_rasterize_video_menu(menu, dispatch, true);
        configure_rasterize_vector_mask_menu(menu, dispatch, true);
        auto* mask = find(menu, "rasterize-vector-mask");
        auto* shape = find(menu, "rasterize-shape"); auto* video = find(menu, "rasterize-video");
        require(mask && mask->enabled && mask->triggered && shape && shape->triggered && video && video->triggered,
                "Rasterize Vector Mask did not preserve sibling commands");
        mask->triggered(); shape->triggered(); video->triggered();
        require(masks == 1 && shapes == 1 && videos == 1, "A rasterization item reached the wrong owner action");
        configure_rasterize_vector_mask_menu(menu, dispatch, false);
        mask = find(menu, "rasterize-vector-mask"); shape = find(menu, "rasterize-shape"); video = find(menu, "rasterize-video");
        require(mask && !mask->enabled && !mask->triggered && shape && shape->triggered && video && video->triggered,
                "Disabling Vector Mask changed its siblings or retained a callback");
    }
    require(menu_action_respects_text_focus(Action::rasterize_vector_mask) &&
            !quick_mask_allows_action(Action::rasterize_vector_mask),
            "Vector mask rasterization ignored text or quick-mask ownership");
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

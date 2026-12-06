#include <Application/AppMenu.h>
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* found = find(item.children, id)) return found;
    }
    return nullptr;
}
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
} // namespace

int main() try {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        int calls = 0;
        auto dispatch = [&](Action action) { require(action == Action::rasterize_shape, "Wrong rasterize action"); ++calls; };
        auto menu = application_menu(dispatch, platform);
        configure_rasterize_shape_menu(menu, dispatch, false);
        auto* item = find(menu, "rasterize-shape");
        require(item && !item->enabled && !item->triggered, "Unavailable shapes retained a menu callback");
        configure_rasterize_shape_menu(menu, dispatch, true);
        item = find(menu, "rasterize-shape");
        require(item && item->enabled && bool(item->triggered), "Rasterize Shape was not enabled");
        item->triggered(); require(calls == 1, "Rasterize Shape did not reach its owner");
        configure_rasterize_shape_menu(menu, dispatch, false);
        item = find(menu, "rasterize-shape");
        require(item && !item->enabled && !item->triggered, "A disabled menu retained its callback");
    }
    require(menu_action_respects_text_focus(Action::rasterize_shape) &&
            !quick_mask_allows_action(Action::rasterize_shape),
            "Rasterize Shape ignored focused text or Quick Mask ownership");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

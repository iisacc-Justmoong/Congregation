#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* result = find(item.children, id)) return result;
    }
    return nullptr;
}
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
} // namespace
int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        auto invoked = 0;
        auto dispatch = [&](Action action) { require(action == Action::define_custom_shape_preset, "Wrong shape command"); ++invoked; };
        auto menu = application_menu(dispatch, platform);
        auto* item = find(menu, "define-custom-shape");
        require(item && !item->enabled && !item->triggered, "An unowned shape command was enabled");
        configure_custom_shape_menu(menu, dispatch, true);
        require(item->enabled && bool(item->triggered), "The desktop shape command was unavailable");
        item->triggered();
        require(invoked == 1, "The desktop shape command did not reach its owner");
        configure_custom_shape_menu(menu, dispatch, false);
        require(!item->enabled && !item->triggered, "A disabled shape command retained its callback");
    }
    require(menu_action_respects_text_focus(Action::define_custom_shape_preset) &&
            !quick_mask_allows_action(Action::define_custom_shape_preset),
            "The shape command did not follow the existing focus and Quick Mask rules");
}

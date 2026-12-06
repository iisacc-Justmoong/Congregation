#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
// Menu snapshots are detached values; this fixture opens no desktop window.
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* child = find(item.children, id)) return child;
    }
    return nullptr;
}
} // namespace

int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action called = Action::quit;
        auto menu = application_menu([&](Action value) { called = value; }, platform);
        const auto* item = find(menu, "define-pattern");
        if (!item || !item->enabled || !item->triggered)
            throw std::runtime_error("Define Pattern is unavailable in a desktop menu");
        item->triggered();
        if (called != Action::define_pattern_preset)
            throw std::runtime_error("Define Pattern dispatched an unexpected action");
    }
    if (quick_mask_allows_action(Action::define_pattern_preset))
        throw std::runtime_error("Pattern capture is available during Quick Mask editing");
}

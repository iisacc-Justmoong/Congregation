#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;

namespace {
// Inspect detached menu values only; the test never creates a native window.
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
        auto menu = application_menu([](Action) {}, platform);
        const auto* item = find(menu, "define-brush-preset");
        if (!item || !item->enabled || !item->triggered)
            throw std::runtime_error("Define Brush Preset is unavailable on a desktop menu");
    }
}

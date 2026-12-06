#include <Application/AppMenu.h>
#include <Application/MenuShortcuts.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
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
        Action invoked{};
        auto menu = application_menu([&](Action action) { invoked = action; }, platform);
        auto* master = find(menu, "view-snap");
        auto* grid = find(menu, "view-snap-grid");
        auto* layers = find(menu, "view-snap-layers");
        auto* bounds = find(menu, "view-snap-document-bounds");
        auto* none = find(menu, "view-snap-none");
        require(master && master->enabled && master->triggered && master->shortcut &&
                    master->shortcut->key == ";" && master->shortcut->shift,
                "The master snap command or shortcut is unavailable");
        require(grid && !grid->enabled && grid->triggered && bounds && bounds->enabled && bounds->checked &&
                    bounds->triggered && none && none->enabled && none->triggered,
                "Snap target availability is incorrect");
        require(layers && layers->enabled && layers->triggered,
                "Layer content must be available as a snap target on each desktop backend");
        master->triggered(); require(invoked == Action::toggle_snap, "Master snap did not reach its owner");
        layers->triggered(); require(invoked == Action::snap_to_layers, "Layer targets did not reach their owner");
        bounds->triggered(); require(invoked == Action::snap_to_document_bounds, "Bounds did not reach its owner");
        none->triggered(); require(invoked == Action::snap_to_none, "None did not reach its owner");
        set_snap_menu_state(menu, {.enabled=true,.grid=true,.document_bounds=true,.layers=true}, true);
        require(master->checked && grid->enabled && grid->checked && bounds->checked && layers->checked,
                "The menu did not publish the owner's snap state");
        set_snap_menu_state(menu, {.enabled=true,.grid=true,.document_bounds=true}, false);
        require(!grid->enabled, "A hidden grid remained selectable");
        for (const auto* id : {"view-snap-guides", "view-snap-slices", "view-snap-all"})
            require(find(menu,id) && !find(menu,id)->enabled, "An unsupported target was presented as available");
        const bool apple = platform == ii::gui::HostBackend::cocoa;
        const auto shortcut = resolve_menu_shortcut(menu,
            {.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::character,
             .shift=true, .text=":", .control=!apple, .meta=apple}, platform);
        require(shortcut.status == MenuShortcutStatus::matched && shortcut.id == "view-snap",
                "Shift-semicolon did not resolve when the host reported a colon");
    }
}

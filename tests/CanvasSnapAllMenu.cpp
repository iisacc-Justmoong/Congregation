#include <Application/AppMenu.h>
#include <Canvas/SnapSettings.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
// Detached menu values and preferences keep this test independent of any
// desktop window, clipboard, live document or native input service.
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* child = find(item.children, id)) return child;
    }
    return nullptr;
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
} // namespace

int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        bool grid_visible = true;
        CanvasSnapSettings settings{};
        auto dispatch = [&](Action action) {
            require(action == Action::snap_to_all, "All dispatched the wrong command");
            auto next = update_snap_settings({settings, SnapSettingsAction::all, grid_visible});
            require(bool(next), "All could not update the window preference");
            settings = *next;
        };
        auto menu = application_menu(dispatch, platform);
        auto* all = find(menu, "view-snap-all");
        require(all && !all->enabled, "The unconfigured menu must not claim an owner");
        configure_snap_all_menu(menu, dispatch, true);
        require(all->enabled && bool(all->triggered), "All is unavailable on a desktop host");
        all->triggered();
        require(settings.enabled && settings.grid && settings.document_bounds && settings.layers,
                "All did not enable every currently available target");
        grid_visible = false;
        all->triggered();
        require(settings.enabled && !settings.grid && settings.document_bounds && settings.layers,
                "All selected a hidden grid or omitted an available target");
        configure_snap_all_menu(menu, dispatch, false);
        require(!all->enabled && !all->triggered, "An unavailable command retained authority");
    }
    require(menu_action_respects_text_focus(Action::snap_to_all) && quick_mask_allows_action(Action::snap_to_all),
            "All does not follow the existing snap focus and Quick Mask policy");
}

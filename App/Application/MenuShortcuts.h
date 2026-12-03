#pragma once

#include <iiGUI/Desktop.h>
#include <iiGUI/Host.h>
#include <iiGUI/NativeWidgets.h>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {

// A conflict never contains an executable action. The caller owns the menu
// and invokes the returned callback only after accepting a unique match.
enum class MenuShortcutStatus { not_found, matched, conflict };
struct MenuShortcutResult final {
    MenuShortcutStatus status = MenuShortcutStatus::not_found;
    std::string id;
    ii::runtime::Task action;
};

// Resolve one key press against an immutable menu snapshot. Disabled branches
// and pending commands never produce an action. Focused text input retains its
// editing keys; only the grid display toggle may run while it is active. A
// conflicting binding never dispatches, including while text has focus. The
// caller serializes menu replacement with this synchronous read and owns effects.
[[nodiscard]] MenuShortcutResult resolve_menu_shortcut(std::span<const ii::gui::AppMenuItem> menu,
                                                        const ii::gui::WidgetInput& input,
                                                        ii::gui::HostBackend platform);

// Return a value-owned native menu copy without unmodified key equivalents.
// Bare keys remain in the shared menu for local routing, so native menus cannot
// steal text input before the focused widget has a chance to process it.
[[nodiscard]] std::vector<ii::gui::AppMenuItem>
menu_without_unmodified_native_shortcuts(std::span<const ii::gui::AppMenuItem> menu);

} // namespace congregation::native

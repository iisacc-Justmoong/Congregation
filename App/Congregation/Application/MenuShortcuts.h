#pragma once

#include <iiGUI/Desktop.h>
#include <iiGUI/Host.h>
#include <iiGUI/NativeWidgets.h>
#include <array>
#include <span>
#include <string>
#include <string_view>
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

// These display-only commands may be resolved while a text editor owns focus.
// A value-owned array keeps the caller's policy explicit for each dispatch.
[[nodiscard]] constexpr std::array<std::string_view, 3> text_safe_menu_shortcuts() noexcept {
    return {"view-show-grid", "view-extras", "find-layers"};
}

// Resolve one key press against an immutable menu snapshot. Disabled branches
// and pending commands never produce an action. Focused text input retains its
// editing keys except for command IDs explicitly permitted by the caller. A
// conflicting binding never dispatches, including while text has focus. The
// caller owns both input ranges for this synchronous read, serializes menu
// replacement, and owns the effects of invoking a returned callback.
[[nodiscard]] MenuShortcutResult resolve_menu_shortcut(std::span<const ii::gui::AppMenuItem> menu,
                                                        const ii::gui::WidgetInput& input,
                                                        ii::gui::HostBackend platform,
                                                        std::span<const std::string_view> text_safe_ids = {});

// Return a value-owned native menu copy without unmodified key equivalents.
// Bare keys remain in the shared menu for local routing, so native menus cannot
// steal text input before the focused widget has a chance to process it.
[[nodiscard]] std::vector<ii::gui::AppMenuItem>
menu_without_unmodified_native_shortcuts(std::span<const ii::gui::AppMenuItem> menu);

} // namespace congregation::native

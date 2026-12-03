#include "MenuShortcuts.h"

namespace congregation::native {
namespace {

// Menu letters are case-insensitive; punctuation remains a logical key value
// supplied by the host rather than an assumed physical keyboard position.
char lower_ascii(char value) noexcept {
    return value >= 'A' && value <= 'Z' ? char(value - 'A' + 'a') : value;
}

bool matches(const ii::gui::AppShortcut& shortcut, const ii::gui::WidgetInput& input,
             ii::gui::HostBackend platform) noexcept {
    if (shortcut.key.size() != 1 || input.text.size() != 1) return false;
    const bool apple = platform == ii::gui::HostBackend::cocoa || platform == ii::gui::HostBackend::uikit;
    const bool control = shortcut.control || (!apple && shortcut.meta);
    const bool meta = apple && shortcut.meta;
    if (input.control != control || input.meta != meta || input.alt != shortcut.alt) return false;

    const char expected = lower_ascii(shortcut.key.front());
    const char actual = lower_ascii(input.text.front());
    // Both Ctrl+= and the keyboard-layout-dependent Ctrl+Shift++ are common
    // ways to express the menu's unshifted "+" zoom shortcut.
    if (expected == '+' && !shortcut.shift && (actual == '+' || actual == '=')) return true;
    return input.shift == shortcut.shift && actual == expected;
}

void collect(std::span<const ii::gui::AppMenuItem> rows, const ii::gui::WidgetInput& input,
             ii::gui::HostBackend platform, MenuShortcutResult& result) {
    for (const auto& row : rows) {
        if (result.status == MenuShortcutStatus::conflict) return;
        if (!row.enabled || row.separator) continue;
        if (!row.children.empty()) {
            collect(row.children, input, platform, result);
            continue;
        }
        if (!row.triggered || !row.shortcut || !matches(*row.shortcut, input, platform)) continue;
        if (result.status == MenuShortcutStatus::matched) {
            result = {.status = MenuShortcutStatus::conflict};
            return;
        }
        result = {.status = MenuShortcutStatus::matched, .id = row.id, .action = row.triggered};
    }
}

} // namespace

MenuShortcutResult resolve_menu_shortcut(std::span<const ii::gui::AppMenuItem> menu,
                                          const ii::gui::WidgetInput& input,
                                          ii::gui::HostBackend platform) {
    if (input.kind != ii::gui::WidgetInputKind::key_down || input.key != ii::gui::WidgetKey::character)
        return {};
    MenuShortcutResult result;
    collect(menu, input, platform, result);
    // A display-only grid toggle is safe during text editing. Decide only
    // after collecting all matches so an ambiguous binding is never stolen
    // from the focused editor or dispatched as an arbitrary menu action.
    if (input.text_input_active && result.status == MenuShortcutStatus::matched && result.id != "view-show-grid")
        return {};
    return result;
}

std::vector<ii::gui::AppMenuItem>
menu_without_unmodified_native_shortcuts(std::span<const ii::gui::AppMenuItem> menu) {
    std::vector<ii::gui::AppMenuItem> result(menu.begin(), menu.end());
    for (auto& row : result) {
        if (row.shortcut && !row.shortcut->meta && !row.shortcut->control &&
            !row.shortcut->alt && !row.shortcut->shift && row.shortcut->key.size() == 1 &&
            static_cast<unsigned char>(row.shortcut->key.front()) >= 0x20 &&
            static_cast<unsigned char>(row.shortcut->key.front()) <= 0x7e)
            row.shortcut.reset();
        row.children = menu_without_unmodified_native_shortcuts(row.children);
    }
    return result;
}

} // namespace congregation::native

#include "MenuShortcuts.h"
#include <algorithm>

namespace congregation::native {
namespace {

// Menu letters are case-insensitive; punctuation remains a logical key value
// supplied by the host rather than an assumed physical keyboard position.
char lower_ascii(char value) noexcept {
    return value >= 'A' && value <= 'Z' ? char(value - 'A' + 'a') : value;
}

bool matches(const ii::gui::AppShortcut& shortcut, const ii::gui::WidgetInput& input,
             ii::gui::HostBackend platform) noexcept {
    if (shortcut.key.empty() || input.text.empty()) return false;
    const bool apple = platform == ii::gui::HostBackend::cocoa || platform == ii::gui::HostBackend::uikit;
    const bool control = shortcut.control || (!apple && shortcut.meta);
    const bool meta = apple && shortcut.meta;
    if (input.control != control || input.meta != meta || input.alt != shortcut.alt) return false;
    // Function-key names and non-ASCII key equivalents are complete logical
    // identities, while ASCII punctuation still follows keyboard layout rules.
    if (shortcut.key.size() != 1 || input.text.size() != 1)
        return input.shift == shortcut.shift && shortcut.key == input.text;

    const char expected = lower_ascii(shortcut.key.front());
    // Native Wayland/X11 character events report braces when Shift is held;
    // menu shortcuts retain the physical unshifted bracket key identity.
    char actual = lower_ascii(input.text.front());
    if (input.shift && actual == '{') actual = '[';
    if (input.shift && actual == '}') actual = ']';
    if (input.shift && expected == ';' && actual == ':') actual = ';';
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

std::vector<ii::gui::AppMenuItem> without_native_text_shortcuts(
    std::span<const ii::gui::AppMenuItem> menu,bool sequence_scope) {
    std::vector<ii::gui::AppMenuItem> result(menu.begin(),menu.end());
    for (auto& row:result) {
        const bool sequence=sequence_scope || row.id=="sequence";
        if (row.shortcut && !row.shortcut->meta && !row.shortcut->control && !row.shortcut->alt &&
            (!row.shortcut->shift || sequence) && row.shortcut->key.size()==1 &&
            ((static_cast<unsigned char>(row.shortcut->key.front())>=0x20 &&
              static_cast<unsigned char>(row.shortcut->key.front())<=0x7e) ||
             (sequence && row.shortcut->key=="\r")))
            row.shortcut.reset();
        row.children=without_native_text_shortcuts(row.children,sequence);
    }
    return result;
}
} // namespace

MenuShortcutResult resolve_menu_shortcut(std::span<const ii::gui::AppMenuItem> menu,
                                          const ii::gui::WidgetInput& input,
                                          ii::gui::HostBackend platform,
                                          std::span<const std::string_view> text_safe_ids) {
    if (input.kind != ii::gui::WidgetInputKind::key_down || input.key != ii::gui::WidgetKey::character)
        return {};
    MenuShortcutResult result;
    collect(menu, input, platform, result);
    // Apply the caller's focus policy only after detecting conflicts, so an
    // ambiguous binding can never dispatch an arbitrary action.
    if (input.text_input_active && result.status == MenuShortcutStatus::matched &&
        std::ranges::find(text_safe_ids, result.id) == text_safe_ids.end())
        return {};
    return result;
}

std::vector<ii::gui::AppMenuItem>
menu_without_unmodified_native_shortcuts(std::span<const ii::gui::AppMenuItem> menu) {
    return without_native_text_shortcuts(menu,false);
}

} // namespace congregation::native

#pragma once

#include <iiGUI>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// Detached labels and stable identities supplied by the owning window. The
// menu never owns or retains a mutable document or filesystem capability.
struct DocumentMenuEntry {
    std::string id, title;
    bool active = false;
};
struct DocumentMenuState {
    std::vector<std::string> recent;
    std::vector<DocumentMenuEntry> documents;
    bool busy = false;
    // The window owns this index; a stale index is clamped when projected.
    std::size_t document_page = 0, recent_page = 0;
};

// A page keeps all document identities reachable while bounding native menu
// resources. Recent paths, a separator, document rows and two page commands
// together need at most this many entries in the full menu tree.
inline constexpr std::size_t document_menu_page_size = 8;
inline constexpr std::size_t document_menu_dynamic_capacity =
    document_menu_page_size + 2 + 1 + document_menu_page_size + 2;

// Project one session snapshot onto existing File and Window menus. Callbacks
// receive copied values. Missing menu containers, invalid duplicate IDs or
// multiple active entries fail without replacing either menu's previous rows.
// The host owns publication and serializes all calls on its UI thread.
[[nodiscard]] bool update_document_menu(std::vector<ii::gui::AppMenuItem>&, const DocumentMenuState&,
    std::function<void(std::string)> open_recent, std::function<void(std::string)> activate_document,
    std::function<void(std::size_t)> change_page = {},
    std::function<void(std::size_t)> change_recent_page = {});

// Return unused dynamic document/recent slots in an existing menu snapshot.
// The ratio projection can reserve them before accepting an additional preset.
// Missing containers or an inconsistent projection return no value.
[[nodiscard]] std::optional<std::size_t>
document_menu_reserved_capacity(const std::vector<ii::gui::AppMenuItem>& menus);
} // namespace congregation::native

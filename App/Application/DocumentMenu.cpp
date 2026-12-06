#include "DocumentMenu.h"

#include <algorithm>
#include <ranges>
#include <set>
#include <utility>

namespace congregation::native {
bool update_document_menu(std::vector<ii::gui::AppMenuItem>& menus, const DocumentMenuState& state,
                          std::function<void(std::string)> open_recent,
                          std::function<void(std::string)> activate_document,
                          std::function<void(std::size_t)> change_page,
                          std::function<void(std::size_t)> change_recent_page)
{
    using ii::gui::AppMenuItem;
    const auto file = std::ranges::find(menus, "file", &AppMenuItem::id);
    const auto window = std::ranges::find(menus, "window", &AppMenuItem::id);
    if (file == menus.end() || window == menus.end() || state.recent.size() > 20) return false;
    const auto recent = std::ranges::find(file->children, "open-recent", &AppMenuItem::id);
    if (recent == file->children.end()) return false;
    std::set<std::string> ids, paths;
    unsigned active = 0;
    for (const auto& document : state.documents) {
        if (document.id.empty() || document.title.empty() || !ids.insert(document.id).second) return false;
        active += document.active ? 1 : 0;
    }
    if (active > 1 || (!state.documents.empty() && active != 1)) return false;
    for (const auto& path : state.recent)
        if (path.empty() || !paths.insert(path).second) return false;

    // Build both complete projections before changing either menu. Rebuilding
    // removes only rows owned by this projection and preserves static rows.
    std::vector<AppMenuItem> recent_rows;
    const auto recent_pages = state.recent.empty() ? 1 : 1 + (state.recent.size() - 1) / document_menu_page_size;
    const auto recent_page = std::min(state.recent_page, recent_pages - 1);
    const auto recent_first = recent_page * document_menu_page_size;
    const auto recent_end = std::min(state.recent.size(), recent_first + document_menu_page_size);
    recent_rows.reserve(std::max<std::size_t>(1, recent_end - recent_first) + (recent_pages > 1 ? 2 : 0));
    for (std::size_t index = recent_first; index < recent_end; ++index) {
        auto path = state.recent[index];
        AppMenuItem item{.id = "document-recent-" + std::to_string(index), .title = path,
                         .enabled = !state.busy && bool(open_recent)};
        item.triggered = [callback = open_recent, path = std::move(path)] {
            if (callback) callback(path);
        };
        recent_rows.push_back(std::move(item));
    }
    if (recent_rows.empty())
        recent_rows.push_back({.id = "document-recent-empty", .title = "No Recent Documents", .enabled = false});
    if (recent_pages > 1) {
        AppMenuItem previous{.id = "document-recent-previous", .title = "Previous Recent Documents",
                             .enabled = !state.busy && recent_page > 0 && bool(change_recent_page)};
        previous.triggered = [callback = change_recent_page, recent_page] {
            if (callback && recent_page > 0) callback(recent_page - 1);
        };
        recent_rows.push_back(std::move(previous));
        AppMenuItem next{.id = "document-recent-next", .title = "Next Recent Documents",
                         .enabled = !state.busy && recent_page + 1 < recent_pages && bool(change_recent_page)};
        next.triggered = [callback = change_recent_page, recent_page, recent_pages] {
            if (callback && recent_page + 1 < recent_pages) callback(recent_page + 1);
        };
        recent_rows.push_back(std::move(next));
    }

    auto window_rows = window->children;
    std::erase_if(window_rows, [](const AppMenuItem& item) {
        return item.id == "document-window-separator" || item.id == "document-window-previous" ||
               item.id == "document-window-next" || item.id.starts_with("document-window-entry-");
    });
    if (!state.documents.empty()) window_rows.push_back({.id = "document-window-separator", .separator = true});
    const auto pages = state.documents.empty() ? 1 : 1 + (state.documents.size() - 1) / document_menu_page_size;
    const auto page = std::min(state.document_page, pages - 1);
    const auto first = page * document_menu_page_size;
    const auto end = std::min(state.documents.size(), first + document_menu_page_size);
    for (std::size_t index = first; index < end; ++index) {
        const auto& document = state.documents[index];
        AppMenuItem item{.id = "document-window-entry-" + std::to_string(index), .title = document.title,
                         .enabled = !state.busy && bool(activate_document), .checked = document.active};
        item.triggered = [callback = activate_document, id = document.id] {
            if (callback) callback(id);
        };
        window_rows.push_back(std::move(item));
    }
    if (pages > 1) {
        AppMenuItem previous{.id = "document-window-previous", .title = "Previous Documents",
                             .enabled = !state.busy && page > 0 && bool(change_page)};
        previous.triggered = [callback = change_page, page] { if (callback && page > 0) callback(page - 1); };
        window_rows.push_back(std::move(previous));
        AppMenuItem next{.id = "document-window-next", .title = "Next Documents",
                         .enabled = !state.busy && page + 1 < pages && bool(change_page)};
        next.triggered = [callback = change_page, page, pages] { if (callback && page + 1 < pages) callback(page + 1); };
        window_rows.push_back(std::move(next));
    }
    recent->children.swap(recent_rows);
    window->children.swap(window_rows);
    return true;
}

std::optional<std::size_t> document_menu_reserved_capacity(const std::vector<ii::gui::AppMenuItem>& menus)
{
    using ii::gui::AppMenuItem;
    const auto file = std::ranges::find(menus, "file", &AppMenuItem::id);
    const auto window = std::ranges::find(menus, "window", &AppMenuItem::id);
    if (file == menus.end() || window == menus.end()) return std::nullopt;
    const auto recent = std::ranges::find(file->children, "open-recent", &AppMenuItem::id);
    if (recent == file->children.end() || recent->children.size() > document_menu_page_size + 2) return std::nullopt;
    std::size_t used = recent->children.size();
    for (const auto& item : window->children) {
        if (item.id == "document-window-separator" || item.id == "document-window-previous" ||
            item.id == "document-window-next" || item.id.starts_with("document-window-entry-")) ++used;
    }
    if (used > document_menu_dynamic_capacity) return std::nullopt;
    return document_menu_dynamic_capacity - used;
}
} // namespace congregation::native

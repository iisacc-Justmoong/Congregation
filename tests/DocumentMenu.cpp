#include <Application/AppMenu.h>
#include <Application/DocumentMenu.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem& child(ii::gui::AppMenuItem& parent, const std::string& id) {
    auto found = std::ranges::find(parent.children, id, &ii::gui::AppMenuItem::id);
    if (found == parent.children.end()) throw std::runtime_error("menu item missing: " + id);
    return *found;
}
}
int main() try {
    for (const auto platform : {ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        auto menus = application_menu([](congregation::ui::Action) {}, platform);
        auto& file = *std::ranges::find(menus, "file", &ii::gui::AppMenuItem::id);
        auto& window = *std::ranges::find(menus, "window", &ii::gui::AppMenuItem::id);
        std::string opened, activated;
        DocumentMenuState state{{"/한글/first.iisc", "/second.png"},
                                {{"first", "First", true}, {"second", "Second", false}}, false};
        auto open = [&](std::string path) { opened = std::move(path); };
        auto activate = [&](std::string id) { activated = std::move(id); };
        check(update_document_menu(menus, state, open, activate), "cannot project document menu");
        auto& recent = child(file, "open-recent");
        check(recent.children.size() == 2 && recent.children[0].title == state.recent[0] &&
              recent.children[1].title == state.recent[1], "recent menu lost paths or order");
        recent.children[1].triggered();
        check(opened == state.recent[1], "recent command did not deliver its own path");
        check(window.children.size() == 4 && window.children[0].id == "presentation" &&
              window.children[1].separator && window.children[2].checked && !window.children[3].checked,
              "window menu lost its static item or active-document checkmark");
        window.children[3].triggered();
        check(activated == "second", "window menu delivered the wrong document identity");
        check(update_document_menu(menus, state, open, activate) && window.children.size() == 4,
              "repeated menu projection duplicated document rows");
        state.busy = true;
        check(update_document_menu(menus, state, open, activate) && !recent.children[0].enabled &&
              !window.children[2].enabled, "pending document decisions did not disable switching");
        state.documents[1].active = true;
        check(!update_document_menu(menus, state, open, activate) && window.children.size() == 4 &&
              !window.children[2].enabled, "invalid state partially replaced menu rows");
        state = {};
        check(update_document_menu(menus, state, open, activate) && window.children.size() == 1 &&
              recent.children.size() == 1 && !recent.children.front().enabled,
              "empty session did not retain static menu items and an inactive recent placeholder");
        for (unsigned index = 0; index < 70; ++index)
            state.documents.push_back({"doc-" + std::to_string(index), "Document " + std::to_string(index), index == 0});
        std::size_t requested_page = 99;
        auto change_page = [&](std::size_t page) { requested_page = page; };
        check(update_document_menu(menus, state, open, activate, change_page), "cannot project a large document session");
        check(window.children.size() <= 12 && child(window, "document-window-next").enabled,
              "a large document session did not expose a bounded first page");
        check(!child(window, "document-window-previous").enabled && child(window, "document-window-entry-0").checked,
              "the first page did not preserve its active document");
        child(window, "document-window-next").triggered();
        check(requested_page == 1, "the next command requested the wrong page");
        state.document_page = requested_page;
        for (unsigned index = 0; index < 20; ++index) state.recent.push_back("/recent-" + std::to_string(index));
        std::size_t requested_recent_page = 99;
        auto change_recent_page = [&](std::size_t page) { requested_recent_page = page; };
        check(update_document_menu(menus, state, open, activate, change_page, change_recent_page), "cannot project the middle page");
        check(child(window, "document-window-entry-8").title == "Document 8" &&
              child(window, "document-window-entry-15").title == "Document 15" &&
              child(window, "document-window-previous").enabled && child(window, "document-window-next").enabled,
              "the middle page lost documents or navigation");
        child(window, "document-window-entry-15").triggered();
        check(activated == "doc-15", "a paged row lost the document identity");
        check(document_menu_reserved_capacity(menus) == 0, "the maximum dynamic projection was not reserved");
        check(recent.children.size() == 10 && child(recent, "document-recent-next").enabled &&
              !child(recent, "document-recent-previous").enabled, "recent paths were not paginated");
        child(recent, "document-recent-next").triggered();
        check(requested_recent_page == 1, "the next recent page was not requested");
        state.recent_page = requested_recent_page;
        check(update_document_menu(menus, state, open, activate, change_page, change_recent_page), "cannot project recent page two");
        child(recent, "document-recent-8").triggered();
        check(opened == "/recent-8", "the paged recent command lost its path");
        child(window, "document-window-next").triggered();
        check(requested_page == 2, "the next document page was not reachable");
        state.document_page = 100;
        state.recent_page = 100;
        check(update_document_menu(menus, state, open, activate, change_page, change_recent_page) &&
              child(window, "document-window-entry-69").title == "Document 69" &&
              !child(window, "document-window-next").enabled &&
              child(recent, "document-recent-19").title == "/recent-19" &&
              !child(recent, "document-recent-next").enabled,
              "a stale page index was not clamped to the last valid page");
        state.busy = true;
        check(update_document_menu(menus, state, open, activate, change_page, change_recent_page) &&
              !child(window, "document-window-previous").enabled && !child(recent, "document-recent-previous").enabled,
              "a pending document decision left page navigation enabled");
    }
    std::cout << "DOCUMENT_MENU_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;

namespace {
// The menu tree is an owned value. This lookup opens no desktop host and the
// returned pointer is valid only until the tree is modified or destroyed.
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* child = find(item.children, id)) return child;
    }
    return nullptr;
}

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
} // namespace

int main() {
    for (const auto platform : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                          ii::gui::HostBackend::wayland, ii::gui::HostBackend::x11}) {
        Action called = Action::quit;
        auto dispatch = [&](Action action) { called = action; };
        auto menu = application_menu(dispatch, platform);
        auto* subject = find(menu, "select-subject");
        auto* sky = find(menu, "select-sky");
        require(subject && sky && !subject->enabled && !sky->enabled,
                "Semantic commands must begin unavailable before an owner enables them");

        configure_semantic_selection_menu(menu, dispatch, true);
        require(subject->enabled && subject->triggered && sky->enabled && sky->triggered,
                "Semantic commands are unavailable on a desktop menu");
        subject->triggered();
        require(called == Action::select_subject, "Subject dispatched an unexpected action");
        sky->triggered();
        require(called == Action::select_sky, "Sky dispatched an unexpected action");

        configure_semantic_selection_menu(menu, dispatch, false);
        require(!subject->enabled && !sky->enabled, "Unavailable commands remained enabled");
        configure_semantic_selection_menu(menu, dispatch, true);
        require(subject->enabled && sky->enabled, "Semantic commands did not become available again");
    }
    require(menu_action_respects_text_focus(Action::select_subject) &&
            menu_action_respects_text_focus(Action::select_sky),
            "Semantic selection must respect text focus");
    require(!quick_mask_allows_action(Action::select_subject) &&
            !quick_mask_allows_action(Action::select_sky),
            "Semantic selection must not replace an uncommitted Quick Mask");
}

#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using congregation::ui::Action;

namespace {
// Menu values and dispatch are detached; this test never creates a window.
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) {
        if (item.id == id) return &item;
        if (auto* found = find(item.children, id)) return found;
    }
    return nullptr;
}
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    constexpr std::array ids{"sequence-gap-next-sequence", "sequence-gap-previous-sequence",
                             "sequence-gap-next-track", "sequence-gap-previous-track"};
    for (const auto host : std::array{ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                      ii::gui::HostBackend::x11, ii::gui::HostBackend::wayland}) {
        std::vector<Action> received;
        const std::function<void(Action)> dispatch = [&](Action action) { received.push_back(action); };
        auto menu = application_menu(dispatch, host);
        const auto* parent = find(menu, "sequence-go-to-gap");
        require(parent && parent->children.size() == 1 && !parent->children.front().enabled,
                "The detached default unexpectedly has gap navigation authority");
        configure_timeline_gap_menu(menu, dispatch, true, true);
        for (const auto* id : ids) {
            auto* item = find(menu, id);
            require(item && item->enabled && bool(item->triggered),
                    "The gap navigation command is unavailable on a desktop host");
            item->triggered();
            require(menu_action_respects_text_focus(received.back()) && !quick_mask_allows_action(received.back()),
                    "Gap navigation bypasses text focus or an unfinished Quick Mask");
        }
        require(received.size() == ids.size(), "A gap command was not dispatched once");
        for (std::size_t left = 0; left < received.size(); ++left)
            for (std::size_t right = left + 1; right < received.size(); ++right)
                require(received[left] != received[right], "Two gap commands share an action");
        configure_timeline_gap_menu(menu, dispatch, true, false);
        for (std::size_t index = 0; index < ids.size(); ++index) {
            const auto* item = find(menu, ids[index]);
            require(item && item->enabled == (index < 2) && bool(item->triggered) == (index < 2),
                    "Track availability did not update the detached gap commands");
        }
    }
}

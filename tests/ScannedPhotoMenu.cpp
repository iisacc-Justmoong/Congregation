#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto& item:items) {
        if (item.id==id) return &item;
        if (auto* child=find(item.children,id)) return child;
    }
    return nullptr;
}
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() {
    for (auto backend:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                 ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> calls;
        auto dispatch=[&](Action action) { calls.push_back(action); };
        auto menu=application_menu(dispatch,backend);
        auto* command=find(menu,"crop-straighten-photos");
        require(command && !command->enabled && !command->triggered,"unowned scan command was enabled");
        configure_scanned_photo_menu(menu,dispatch,true);
        require(command->enabled && bool(command->triggered),"scan command unavailable on a desktop host");
        command->triggered();
        require(calls==std::vector<Action>{Action::crop_and_straighten_photos},"scan menu dispatched the wrong action");
        configure_scanned_photo_menu(menu,dispatch,false);
        require(!command->enabled && !command->triggered,"revoked scan command retained a callback");
    }
}

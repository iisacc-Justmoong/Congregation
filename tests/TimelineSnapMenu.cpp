#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
// Detached menu values cannot create a native window or alter a document.
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto& item:items) { if (item.id==id) return &item; if (auto* found=find(item.children,id)) return found; }
    return nullptr;
}
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() {
    for (const auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                    ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}) {
        Action received=Action::quit; int calls=0;
        const std::function<void(Action)> dispatch=[&](Action action) { received=action; ++calls; };
        auto menu=application_menu(dispatch,host);
        auto* item=find(menu,"sequence-snap");
        require(item && !item->enabled && !item->triggered,"The detached default unexpectedly has authority");
        configure_timeline_snap_menu(menu,dispatch,true);
        require(item && item->enabled && bool(item->triggered),"Timeline snap is unavailable on a desktop host");
        require(item->shortcut && item->shortcut->key=="s" && !item->shortcut->meta,
                "The timeline snap shortcut differs");
        item->triggered();
        require(calls==1 && received!=Action::quit && menu_action_respects_text_focus(received) &&
                quick_mask_allows_action(received),"Timeline snap dispatch bypasses focus or interaction policy");
        require(set_menu_checked(menu,"sequence-snap",true) && item->checked,
                "Timeline snap checked state cannot be projected");
        require(set_menu_checked(menu,"sequence-snap",false) && !item->checked,
                "Timeline snap checked state cannot be cleared");
        configure_timeline_snap_menu(menu,dispatch,false);
        require(!item->enabled && !item->triggered,"A disabled snapshot retained timeline snap authority");
    }
}

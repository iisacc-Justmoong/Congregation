#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto& item:items) {if(item.id==id)return &item;if(auto* found=find(item.children,id))return found;}
    return nullptr;
}
}
int main() {
    for (const auto platform:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                        ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        int called=0;
        auto dispatch=[&](Action action) {check(action==Action::defringe_layer,"Wrong menu action");++called;};
        auto menu=application_menu(dispatch,platform);
        configure_defringe_menu(menu,dispatch,true);
        auto* item=find(menu,"defringe");check(item && item->enabled && item->triggered,"Defringe menu did not activate");
        item->triggered();check(called==1,"Defringe did not dispatch");
        configure_defringe_menu(menu,dispatch,false);item=find(menu,"defringe");
        check(item && !item->enabled && !item->triggered,"An unavailable menu retained its callback");
    }
    check(menu_action_respects_text_focus(Action::defringe_layer) && !quick_mask_allows_action(Action::defringe_layer),
          "Defringe ignored text focus or an active quick mask");
}

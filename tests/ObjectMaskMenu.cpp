#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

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
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
}
int main() {
    for (const auto platform:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                        ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        Action called=Action::quit;auto dispatch=[&](Action action){called=action;};
        auto menu=application_menu(dispatch,platform);auto* item=find(menu,"mask-all-objects");
        check(item && !item->enabled,"object masking begins disabled until the document owner enables it");
        configure_object_mask_menu(menu,dispatch,true);
        check(item->enabled && bool(item->triggered),"object masking must be available on every desktop menu");
        item->triggered();check(called==Action::mask_all_objects,"object masking dispatched the wrong action");
        configure_object_mask_menu(menu,dispatch,false);
        check(!item->enabled && !item->triggered,"a disabled object command must release its callback");
    }
    check(menu_action_respects_text_focus(Action::mask_all_objects) && !quick_mask_allows_action(Action::mask_all_objects),
          "object masking must respect text and uncommitted quick-mask interactions");
}

#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> rows,std::string_view id) {
    for (auto& item:rows) {
        if (item.id==id) return &item;
        if (auto* nested=find(item.children,id)) return nested;
    }
    return nullptr;
}
}
int main() {
    for (auto platform:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                  ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        Action received=Action::quit;
        auto dispatch=[&](Action action) { received=action; };
        auto menu=application_menu(dispatch,platform);
        configure_immediate_adjustments_menu(menu,dispatch,true);
        auto* entry=find(menu,"image-adjust-equalize");
        check(entry && entry->enabled && entry->triggered,"Equalize must be available with a document");
        entry->triggered();
        check(received==Action::image_adjust_equalize &&
              menu_action_respects_text_focus(received) && !quick_mask_allows_action(received),
              "Equalize must dispatch safely for the active editing context");
        configure_immediate_adjustments_menu(menu,dispatch,false);
        entry=find(menu,"image-adjust-equalize");
        check(entry && !entry->enabled && !entry->triggered,"Unavailable Equalize must not retain authority");
    }
}

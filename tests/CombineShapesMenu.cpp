#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items,std::string_view id){
    for(auto& item:items){if(item.id==id)return &item;if(auto* found=find(item.children,id))return found;}return nullptr;
}
}
int main(){
 for(auto platform:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}){
    Action received=Action::quit;auto dispatch=[&](Action action){received=action;};auto menu=application_menu(dispatch,platform);
    configure_combine_shapes_menu(menu,dispatch,true);configure_combine_shapes_menu(menu,dispatch,true);
    for(const auto& [id,action]:std::array{std::pair{"combine-shapes-union",Action::combine_shapes_union},
        std::pair{"combine-shapes-subtract",Action::combine_shapes_subtract},std::pair{"combine-shapes-intersect",Action::combine_shapes_intersect},
        std::pair{"combine-shapes-xor",Action::combine_shapes_xor}}){
        auto* item=find(menu,id);check(item && item->enabled && item->triggered,"A Boolean menu command is unavailable");
        received=Action::quit;item->triggered();check(received==action && menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),"Boolean dispatch ignored active focus");
    }
    const auto* merge=find(menu,"combine-shapes-merge-components");check(merge && !merge->enabled && !merge->triggered,"Unimplemented path flattening was enabled");
    configure_combine_shapes_menu(menu,dispatch,false);
    for(auto id:{"combine-shapes-union","combine-shapes-subtract","combine-shapes-intersect","combine-shapes-xor"}){
        const auto* item=find(menu,id);check(item && !item->enabled && !item->triggered,"A disabled command retained authority");
    }
 }
}

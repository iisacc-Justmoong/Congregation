#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;using congregation::ui::Action;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
 for(auto& item:menu){if(item.id==id)return &item;if(auto* found=find(item.children,id))return found;}return nullptr;
}
}
int main(){
 for(auto backend:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}){
  Action received=Action::quit;auto dispatch=[&](Action value){received=value;};auto menu=application_menu(dispatch,backend);
  configure_blank_video_menu(menu,dispatch,true);configure_video_import_menu(menu,dispatch,true);configure_video_import_menu(menu,dispatch,true);
  auto* item=find(menu,"new-video-layer-file");check(item && item->enabled && item->triggered,"File video import is unavailable");
  item->triggered();check(received==Action::new_video_layer_from_file && menu_action_respects_text_focus(received) &&
                          !quick_mask_allows_action(received),"Import bypassed focus");
  configure_video_import_menu(menu,dispatch,false);item=find(menu,"new-video-layer-file");
  check(item && !item->enabled && !item->triggered,"Disabled video import retained authority");
 }
}

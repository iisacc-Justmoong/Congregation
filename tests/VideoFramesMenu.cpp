#include <Application/AppMenu.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
    for (auto& item:menu) { if (item.id==id) return &item; if (auto* child=find(item.children,id)) return child; }
    return nullptr;
}
}
int main() {
    for (auto backend:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                 ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}) {
        Action received=Action::quit; auto dispatch=[&](Action value) { received=value; };
        auto menu=application_menu(dispatch,backend); configure_blank_video_menu(menu,dispatch,true);
        configure_video_frames_menu(menu,dispatch,true); configure_video_frames_menu(menu,dispatch,true);
        for (auto [id,action]:std::array{std::pair{"insert-blank-video-frame",Action::insert_blank_video_frame},
                std::pair{"duplicate-video-frame",Action::duplicate_video_frame},
                std::pair{"delete-video-frame",Action::delete_video_frame}}) {
            auto* item=find(menu,id); check(item && item->enabled && item->triggered,"Video frame command unavailable");
            item->triggered(); check(received==action && menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),
                                     "Video frame dispatch ignored focus");
        }
        configure_video_frames_menu(menu,dispatch,false);
        for (auto id:{"insert-blank-video-frame","duplicate-video-frame","delete-video-frame"}) {
            const auto* item=find(menu,id);check(item && !item->enabled && !item->triggered,"Disabled frame command retained authority");
        }
    }
}

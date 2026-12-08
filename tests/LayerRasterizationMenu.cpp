#include <Application/AppMenu.h>
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
    for (auto& item:menu) {if (item.id==id) return &item;if (auto* child=find(item.children,id)) return child;}
    return nullptr;
}
}
int main() try {
    constexpr std::array ids{"rasterize-fill-content","rasterize-smart-object","rasterize-layer","rasterize-all-layers"};
    constexpr std::array actions{Action::rasterize_fill_content,Action::rasterize_smart_object,
                                 Action::rasterize_layer,Action::rasterize_all_layers};
    for (const auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                   ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> calls;auto dispatch=[&](Action action){calls.push_back(action);};
        auto menu=application_menu(dispatch,host);
        configure_rasterize_content_menu(menu,dispatch,{true,false,true,false});
        for (std::size_t i=0;i<ids.size();++i) {
            auto* item=find(menu,ids[i]);require(item && item->enabled==(i%2==0),"Incorrect content availability");
            require(bool(item->triggered)==item->enabled,"Disabled content retained a callback");
            if (item->enabled) {item->triggered();require(calls.back()==actions[i],"Wrong rasterize action");}
        }
        auto* type=find(menu,"rasterize-type");require(type && !type->enabled && !type->triggered,"An unavailable type layer command was enabled");
        configure_rasterize_content_menu(menu,dispatch,{false,true,false,true});
        for (std::size_t i=0;i<ids.size();++i) {
            auto* item=find(menu,ids[i]);require(item && item->enabled==(i%2==1) && bool(item->triggered)==item->enabled,
                                               "A refreshed menu retained stale authority");
        }
        for (auto action:actions) require(menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),
                                          "Rasterization ignored the active editing context");
        configure_reverse_layers_menu(menu,dispatch,false);
        auto* reverse=find(menu,"layer-arrange-reverse");
        require(reverse && !reverse->enabled && !reverse->triggered,"Unavailable Reverse retained a callback");
        configure_reverse_layers_menu(menu,dispatch,true);reverse=find(menu,"layer-arrange-reverse");
        require(reverse && reverse->enabled && reverse->triggered,"Reverse was not enabled");
        reverse->triggered();require(calls.back()==Action::layer_arrange_reverse,"Reverse reached the wrong owner action");
        require(menu_action_respects_text_focus(Action::layer_arrange_reverse) &&
                !quick_mask_allows_action(Action::layer_arrange_reverse),"Reverse ignored the active editing context");
    }
    return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

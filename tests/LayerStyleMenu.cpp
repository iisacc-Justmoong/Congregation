#include <Application/AppMenu.h>
#include <Application/LayerStyleCommands.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> items, std::string_view id) {
    for (auto& item : items) { if (item.id == id) return &item; if (auto* found=find(item.children,id)) return found; }
    return nullptr;
}
}
int main() {
    using namespace iiSharedCanvas;
    Document document; document.extent={4,4};
    document.layers.emplace_back(StaticBitmapLayer{{"first","First"},StaticSource{"pixels"}});
    document.layers.emplace_back(StaticBitmapLayer{{"second","Second"},StaticSource{"pixels"}});
    LayerStyle effect; layerProperties(document.layers[0]).appearance.styles.effects.push_back(effect);
    const std::vector<std::string> one{"first"}, two{"first","second"};
    const auto single=layer_style_menu_state(document,one,false,false,false,true);
    check(single.copy && !single.paste && single.clear,"Single selection availability differs");
    const auto multiple=layer_style_menu_state(document,two,false,false,true,true);
    check(!multiple.copy && multiple.paste && multiple.clear,"Multiple selection availability differs");
    const auto group=layer_style_menu_state(document,two,true,false,true,true);
    const auto mask=layer_style_menu_state(document,one,false,true,true,true);
    const auto busy=layer_style_menu_state(document,one,false,false,true,false);
    check(!group.copy && !group.paste && !group.clear && !mask.copy && !mask.paste && !mask.clear &&
          !busy.copy && !busy.paste && !busy.clear,"Invalid targets retained menu authority");
    document.relations.locks.setLayer("second",LayerLock::Pixels);
    const auto locked=layer_style_menu_state(document,two,false,false,true,true);
    check(!locked.copy && !locked.paste && !locked.clear,"Locked batch stayed enabled");
    for (auto platform : std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                    ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}) {
        Action received=Action::quit; auto dispatch=[&](Action action){received=action;};
        auto menu=application_menu(dispatch,platform);
        configure_layer_style_menu(menu,dispatch,{true,true,true});
        configure_layer_style_menu(menu,dispatch,{true,true,true});
        for (const auto& [id,action] : std::array{std::pair{"layer-style-copy",Action::copy_layer_style_command},
                   std::pair{"layer-style-paste",Action::paste_layer_style_command},
                   std::pair{"layer-style-clear",Action::clear_layer_style_command}}) {
            auto* item=find(menu,id); check(item && item->enabled && item->triggered,"A style command is unavailable");
            received=Action::quit; item->triggered();
            check(received==action && menu_action_respects_text_focus(action) && !quick_mask_allows_action(action),
                  "Style dispatch ignored focus or active Quick Mask");
        }
        const auto* details=find(menu,"layer-style-blending-options");
        check(details && !details->enabled && !details->triggered,"Deferred style controls became active");
        configure_layer_style_menu(menu,dispatch,{false,false,false});
        for (auto id : {"layer-style-copy","layer-style-paste","layer-style-clear"}) {
            const auto* item=find(menu,id); check(item && !item->enabled && !item->triggered,"A disabled style command retained authority");
        }
    }
}

#include <Application/AppMenu.h>
#include <Canvas/SnapSettings.h>
#include <array>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using congregation::ui::Action;
namespace {
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu,std::string_view id) {
    for (auto& item:menu) {
        if (item.id==id) return &item;
        if (auto* nested=find(item.children,id)) return nested;
    }
    return nullptr;
}
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
}

// The same detached commands must be projected on every desktop host, with
// no retained document or callback when the owning window revokes authority.
int main() {
    for (const auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                                    ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> invoked;
        auto dispatch=[&](Action action){invoked.push_back(action);};
        auto menu=application_menu(dispatch,host);
        auto* create=find(menu,"new-layer-based-slice"); auto* clear=find(menu,"view-clear-slices");
        auto* show=find(menu,"view-show-slices"); auto* snap=find(menu,"view-snap-slices");
        auto* lock=find(menu,"view-lock-slices");
        require(create && clear && show && snap && lock && !create->enabled && !clear->enabled &&
                !show->enabled && !snap->enabled && !lock->enabled,"slice commands need an explicit owner");
        configure_layer_slice_menu(menu,dispatch,true,true,true);
        require(create->enabled && clear->enabled && show->enabled && snap->enabled && !lock->enabled,
                "available slice commands were not projected on a desktop host");
        create->triggered();clear->triggered();show->triggered();snap->triggered();
        require(invoked==std::vector<Action>{Action::new_layer_based_slice,Action::clear_slices,
                                            Action::toggle_slices,Action::snap_to_slices},
                "a slice menu command dispatched the wrong operation");
        configure_layer_slice_menu(menu,dispatch,true,true,true,true);
        require(lock->enabled && lock->checked && bool(lock->triggered),
                "an explicit slice lock owner did not project its state");
        lock->triggered();
        require(invoked.back()==Action::toggle_slice_lock,"the slice lock dispatched the wrong operation");
        CanvasSnapSettings settings; settings.enabled=true;settings.slices=true;
        set_snap_menu_state(menu,settings,false);
        require(snap->checked,"the slice snap checkmark did not follow its window setting");
        const auto all=update_snap_settings({settings,SnapSettingsAction::all,false,true});
        const auto none=update_snap_settings({settings,SnapSettingsAction::none,false,true});
        require(all && all->slices && none && !none->slices,"All or None omitted slice snapping");
        const auto selected=update_snap_settings({CanvasSnapSettings{},SnapSettingsAction::slices,false,true});
        require(selected && selected->enabled && selected->slices && !selected->document_bounds && !selected->layers,
                "selecting slices while disabled retained unrelated targets");
        const auto toggled=update_snap_settings({*selected,SnapSettingsAction::slices,false,true});
        require(toggled && toggled->enabled && !toggled->slices,"slice target did not toggle independently");
        require(!update_snap_settings({settings,SnapSettingsAction::slices,false,false}),
                "an unavailable slice target was enabled without authority");
        configure_layer_slice_menu(menu,dispatch,false,false,false);
        require(!create->enabled && !create->triggered && !clear->enabled && !clear->triggered &&
                !show->enabled && !show->triggered && !snap->enabled && !snap->triggered,
                "revoked slice commands retained a callback");
    }
    require(menu_action_respects_text_focus(Action::toggle_slices) &&
            menu_action_respects_text_focus(Action::snap_to_slices) &&
            quick_mask_allows_action(Action::toggle_slices) && quick_mask_allows_action(Action::snap_to_slices),
            "slice view commands do not follow existing focus and quick-mask policy");
}

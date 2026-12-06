#include "IndependentMainView.generated.h"
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class T> T take(ii::core::Result<T> value) {
    if (!value) {
        if (value.error().cause) std::rethrow_exception(value.error().cause);
        throw std::runtime_error(value.error().message);
    }
    return std::move(*value);
}
void good(ii::core::Result<void> value) {
    if (!value) {
        if (value.error().cause) std::rethrow_exception(value.error().cause);
        throw std::runtime_error(value.error().message);
    }
}
ii::gui::Widget widget(const std::shared_ptr<ii::gui::detail::WidgetState>& tree, std::string_view suffix) {
    auto nodes=take(tree->snapshots());
    auto found=std::ranges::find_if(nodes,[&](const auto& node){return node.id.ends_with(suffix);});
    if(found==nodes.end()) throw std::runtime_error("Main control did not mount: "+std::string(suffix));
    return take(tree->find(found->id));
}
void custom_titlebar() {
    using View=lvui_generated::IndependentMainView;
    using namespace ii::gui;
    require(View::options().chrome==WindowChrome::custom,"The main window did not request custom chrome");
    auto tree=std::make_shared<detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"titlebar-host",{1999,1080}));
    std::shared_ptr<View::Scope> scope;
    unsigned drags=0;
    congregation::ui::Action invoked=congregation::ui::Action::quit;
    good(host.set_content([&](auto& builder){return View::build(builder,{},[&](auto& view){
        view.backend_0.custom_titlebar_visible.set(true);
        view.backend_0.native_titlebar_controls.set(true);
        view.backend_0.titlebar_drag=[&]() -> ii::core::Result<void> {
            ++drags;
            return tree->input({.kind=WidgetInputKind::pointer_cancel});
        };
        view.backend_0.perform=[&](auto action){invoked=action;};
    },&scope);}));
    scope->backend_0.needs_license.set(false);
    scope->backend_0.arbitrary_rotation_open.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree,"/arbitrary-rotation-sheet").snapshot()).opened,
            "Arbitrary rotation sheet did not open");
    good(widget(tree,"/rotation-counterclockwise").activate());
    require(!scope->backend_0.arbitrary_rotation_clockwise.get(), "Rotation direction did not update");
    scope->backend_0.set_arbitrary_rotation_angle("30.5");
    const auto rotation_field=widget(tree,"/rotation-angle");
    const auto rotation_snapshot=take(rotation_field.snapshot());
    require(take(rotation_field.text_content({0,rotation_snapshot.text_length})).text=="30.5",
            "Rotation angle was not bound");
    good(widget(tree,"/rotation-confirm").activate());
    require(invoked==congregation::ui::Action::confirm_arbitrary_rotation, "Rotation confirmation did not reach the owner");
    scope->backend_0.arbitrary_rotation_open.set(false);
    (void)take(tree->drawing_snapshot({1999,1080}));
    scope->backend_0.selection_feather_open.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree,"/selection-feather-sheet").snapshot()).opened,
            "Selection feather sheet did not open");
    scope->backend_0.set_selection_feather_radius("3.5");
    const auto feather_field=widget(tree,"/selection-feather-radius");
    const auto feather_snapshot=take(feather_field.snapshot());
    require(take(feather_field.text_content({0,feather_snapshot.text_length})).text=="3.5",
            "Selection feather radius was not bound");
    good(widget(tree,"/selection-feather-confirm").activate());
    require(invoked==congregation::ui::Action::confirm_selection_feather,
            "Selection feather confirmation did not reach the owner");
    scope->backend_0.selection_feather_open.set(false);
    (void)take(tree->drawing_snapshot({1999,1080}));
    scope->backend_0.selection_resize_title.set("Expand Selection");
    scope->backend_0.selection_resize_open.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree,"/selection-resize-sheet").snapshot()).opened,
            "Selection resize sheet did not open");
    scope->backend_0.set_selection_resize_radius("4");
    const auto size_field=widget(tree,"/selection-resize-radius");
    const auto size_snapshot=take(size_field.snapshot());
    require(take(size_field.text_content({0,size_snapshot.text_length})).text=="4",
            "Selection resize radius was not bound");
    good(widget(tree,"/selection-resize-confirm").activate());
    require(invoked==congregation::ui::Action::confirm_selection_resize,
            "Selection resize confirmation did not reach the owner");
    scope->backend_0.selection_resize_open.set(false);
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto bar=take(widget(tree,"/application-titlebar").snapshot()).bounds;
    const auto controls=take(widget(tree,"/native-window-controls-space").snapshot()).bounds;
    const auto agent=take(widget(tree,"/titlebar-agent").snapshot()).bounds;
    const auto notification=take(widget(tree,"/titlebar-notifications").snapshot()).bounds;
    const auto profile=take(widget(tree,"/titlebar-profile").snapshot()).bounds;
    require(bar.x==0 && bar.y==0 && bar.width==1999 && bar.height==40,
            "The titlebar must fill the window and match the Figma height");
    require(controls.x==8 && controls.width==62 && agent.x==1501 && agent.y==9 && agent.width==364 && agent.height==22 &&
            notification.x==1869 && profile.x==1967 && profile.width==24,
            "The titlebar control layout differs from the Figma geometry");
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=100,.y=20,.buttons=1}));
    require(drags==1,"The titlebar drag region did not deliver its native action");
    const auto export_bounds=take(widget(tree,"/titlebar-export").snapshot()).bounds;
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=export_bounds.x+export_bounds.width/2,
                      .y=export_bounds.y+export_bounds.height/2,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=export_bounds.x+export_bounds.width/2,
                      .y=export_bounds.y+export_bounds.height/2}));
    require(invoked==congregation::ui::Action::export_document,"Titlebar export is not wired");
    good(widget(tree,"/titlebar-settings").activate());
    require(invoked==congregation::ui::Action::preferences,"Titlebar settings is not wired");
    std::string submitted;
    scope->backend_0.agent_present=[&] {
        auto origin=widget(tree,"/titlebar-agent");
        good(widget(tree,"/agent-popup").open_for(origin,0,take(origin.snapshot()).bounds.height));
    };
    scope->backend_0.agent_dismiss=[&] { good(widget(tree,"/agent-popup").close_popup()); };
    scope->backend_0.agent_submit=[&](std::string prompt) { submitted=std::move(prompt); };
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=agent.x+16,.y=agent.y+10,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=agent.x+16,.y=agent.y+10}));
    good(tree->input({.kind=WidgetInputKind::text,.text="Hello agent"}));
    good(tree->input({.kind=WidgetInputKind::key_down,.key=WidgetKey::enter}));
    require(submitted=="Hello agent" && take(widget(tree,"/agent-popup").snapshot()).opened,
            "Agent Enter must submit and open the response popover");
    scope->backend_0.receive_agent_update({congregation::WorkspaceAgentUpdate::Phase::completed,"Ready","Fixture response"},submitted);
    require(take(widget(tree,"/agent-status").snapshot()).text=="Ready" &&
            take(widget(tree,"/agent-response").text_content({0,16})).text=="Fixture response",
            "The agent response and status must update the LVUI popover");
    good(widget(tree,"/agent-close").activate());
    require(!take(widget(tree,"/agent-popup").snapshot()).opened,"The agent popover did not close");
    scope->backend_0.native_titlebar_controls.set(false);
    scope->backend_0.client_titlebar_controls.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto desktop=take(widget(tree,"/client-window-controls").snapshot()).bounds;
    const auto close=take(widget(tree,"/window-close").snapshot()).bounds;
    const auto minimize=take(widget(tree,"/window-minimize").snapshot()).bounds;
    const auto maximize=take(widget(tree,"/window-maximize").snapshot()).bounds;
    require(desktop.x==8 && desktop.width==66 && close.x==8 && minimize.x==30 && maximize.x==52 &&
            close.width==22 && minimize.width==22 && maximize.width==22 &&
            take(widget(tree,"/titlebar-agent").snapshot()).bounds.x==1501,
            "Windows and Linux controls do not match the LVUI Figma titlebar");
    for(const auto& [name,expected]:{
            std::pair{"/window-close",congregation::ui::Action::window_close},
            std::pair{"/window-minimize",congregation::ui::Action::window_minimize},
            std::pair{"/window-maximize",congregation::ui::Action::window_toggle_maximize}}){
        good(widget(tree,name).activate());
        require(invoked==expected,"A titlebar window control dispatched the wrong action");
    }
    scope->backend_0.global_menu.replace({
        {.id="file",.title="File",.children={{.id="open",.title="Open",.triggered=[&]{invoked=congregation::ui::Action::open;}}}},
        {.id="edit",.title="Edit",.children={{.id="undo",.title="Undo",.enabled=false}}}
    });
    scope->backend_0.global_menu_visible.set(true);
    scope->backend_0.global_menu.on_open=[&](const std::string&) {
        const auto buttons=take(tree->snapshots());
        const auto found=std::ranges::find_if(buttons,[](const auto& node) {
            return node.id.ends_with("/global-menu-button") && node.text=="File" && node.visible;
        });
        require(found!=buttons.end(),"The File button is missing from the global menu");
        good(widget(tree,"/global-application-menu-popup").open_for(take(tree->find(found->id)),0,found->bounds.height));
    };
    (void)take(tree->drawing_snapshot({1999,1080}));
    auto titleNodes=take(tree->snapshots());
    auto fileButton=std::ranges::find_if(titleNodes,[](const auto& node) {
        return node.id.ends_with("/global-menu-button") && node.text=="File" && node.visible;
    });
    require(fileButton!=titleNodes.end() && fileButton->bounds.x>=desktop.x+desktop.width && fileButton->bounds.x<agent.x,
            "The global menu is not to the left of the titlebar account controls");
    auto fileControl=take(tree->find(fileButton->id));
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=fileButton->bounds.x+5,.y=fileButton->bounds.y+5,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=fileButton->bounds.x+5,.y=fileButton->bounds.y+5}));
    require(take(widget(tree,"/global-application-menu-popup").snapshot()).opened &&
            scope->backend_0.global_menu_rows.get().size()==1,
            "The File button did not open its current menu rows");
    require(take(fileControl.interaction()).pressed && !take(fileControl.interaction()).focus_visible,
            "The open global menu must keep its button pressed without pointer focus decoration");
    good(widget(tree,"/global-application-menu-popup").close_popup());
    require(!take(fileControl.interaction()).pressed,"The global menu button stayed pressed after the menu closed");
    int keep_open_clicks=0;
    scope->backend_0.global_menu.replace({{.id="file",.title="File",.children={
        {.id="first",.title="First submenu",.children={
            {.id="first-leaf",.title="First leaf",.checked=true},
            {.id="deep",.title="Deep submenu",.children={{.id="deep-leaf",.title="Deep leaf"}}}
        }},
        {.id="second",.title="Second submenu",.children={{.id="second-leaf",.title="Second leaf"}}},
        {.id="keep",.title="Keep open",.triggered=[&]{++keep_open_clicks;}},
        {.id="checked-root",.title="Checked root",.checked=true,.triggered=[] {}}
    }}});
    scope->backend_0.global_menu_heads.get()[0]->children[2]->keep_open=true;
    (void)take(tree->drawing_snapshot({1999,1080}));
    titleNodes=take(tree->snapshots());
    fileButton=std::ranges::find_if(titleNodes,[](const auto& node) {
        return node.id.ends_with("/global-menu-button") && node.text=="File" && node.visible;
    });
    require(fileButton!=titleNodes.end(),"The File button disappeared before the submenu test");
    good(take(tree->find(fileButton->id)).activate());
    const auto visible_item=[&](std::string_view label) {
        auto nodes=take(tree->snapshots());
        return std::ranges::find_if(nodes,[&](const auto& node){return node.text==label&&node.visible;})!=nodes.end();
    };
    auto current=take(tree->snapshots());
    const auto checked_root=std::ranges::find_if(current,[](const auto& node){return node.text=="Checked root"&&node.visible;});
    require(checked_root!=current.end(),"The checked direct menu item was not visible");
    const auto root_bounds=checked_root->visual_bounds;
    const auto root_frame=take(tree->drawing_snapshot({1999,1080}));
    const auto is_root_check=[&](const auto& run) {
        return run.image && run.bounds.width>0 && run.bounds.height>0 &&
               run.bounds.x>=root_bounds.x && run.bounds.y>=root_bounds.y &&
               run.bounds.x+run.bounds.width<=root_bounds.x+root_bounds.width &&
               run.bounds.y+run.bounds.height<=root_bounds.y+root_bounds.height;
    };
    require(std::ranges::any_of(root_frame.images,is_root_check) ||
            std::ranges::any_of(root_frame.overlays,[&](const auto& layer) {
                return std::ranges::any_of(layer.images,is_root_check);
            }),"A checked direct menu command did not draw its LVUI checkmark");
    auto first=std::ranges::find_if(current,[](const auto& node){return node.text=="First submenu"&&node.visible;});
    require(first!=current.end(),"The first submenu item was not visible");
    const auto retired_first_item=take(tree->find(first->id));
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=first->visual_bounds.x+4,.y=first->visual_bounds.y+4,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=first->visual_bounds.x+4,.y=first->visual_bounds.y+4}));
    if (!visible_item("First leaf")) {
        std::string details="Activating the first submenu did not show its contents; active="+
            std::to_string(scope->backend_0.global_menu_heads.get()[0]->children[0]->submenu_content.active.get());
        for (const auto& node:take(tree->snapshots())) if ((node.kind==WidgetKind::popover&&node.opened)||node.text=="First leaf")
            details+=" ["+node.id+" visible="+std::to_string(node.visible)+" opened="+std::to_string(node.opened)+"]";
        throw std::runtime_error(details);
    }
    current=take(tree->snapshots());
    const auto first_leaf=std::ranges::find_if(current,[](const auto& node){return node.text=="First leaf"&&node.visible;});
    require(first_leaf!=current.end(),"The first submenu's active content was not found");
    const auto checked_bounds=first_leaf->visual_bounds;
    const auto checked_frame=take(tree->drawing_snapshot({1999,1080}));
    const auto is_check_in_row=[&](const auto& run) {
        return run.image && run.bounds.width>0 && run.bounds.height>0 &&
               run.bounds.x>=checked_bounds.x && run.bounds.y>=checked_bounds.y &&
               run.bounds.x+run.bounds.width<=checked_bounds.x+checked_bounds.width &&
               run.bounds.y+run.bounds.height<=checked_bounds.y+checked_bounds.height;
    };
    require(std::ranges::any_of(checked_frame.images,is_check_in_row) ||
            std::ranges::any_of(checked_frame.overlays,[&](const auto& layer) {
                return std::ranges::any_of(layer.images,is_check_in_row);
            }),"A checked submenu command did not draw its LVUI checkmark");
    const auto retired_first_leaf=take(tree->find(first_leaf->id));
    const auto deep=std::ranges::find_if(current,[](const auto& node){return node.text=="Deep submenu"&&node.visible;});
    require(deep!=current.end(),"The nested submenu item was not visible");
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=deep->visual_bounds.x+4,.y=deep->visual_bounds.y+4,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=deep->visual_bounds.x+4,.y=deep->visual_bounds.y+4}));
    if (!visible_item("Deep leaf")) {
        std::string details="The nested submenu did not create its contents";
        if (auto failures=scope->binding_failures())
            for (const auto& failure:*failures) details+=" ["+failure.failure.error.message+"]";
        throw std::runtime_error(details);
    }
    current=take(tree->snapshots());
    const auto deep_leaf=std::ranges::find_if(current,[](const auto& node){return node.text=="Deep leaf"&&node.visible;});
    require(deep_leaf!=current.end(),"The nested submenu's content was not found");
    const auto retired_deep_leaf=take(tree->find(deep_leaf->id));
    auto second=std::ranges::find_if(current,[](const auto& node){return node.text=="Second submenu"&&node.visible;});
    require(second!=current.end(),"The second submenu item was not visible");
    good(tree->input({.kind=WidgetInputKind::pointer_down,.x=second->visual_bounds.x+4,.y=second->visual_bounds.y+4,.device=PointerDevice::touch,.buttons=1}));
    good(tree->input({.kind=WidgetInputKind::pointer_up,.x=second->visual_bounds.x+4,.y=second->visual_bounds.y+4,.device=PointerDevice::touch}));
    require(!visible_item("First leaf")&&visible_item("Second leaf"),
            "Activating a sibling left the previous submenu visible");
    require(!retired_first_leaf.snapshot()&&!retired_deep_leaf.snapshot(),
            "Switching submenus retained the first submenu's active content or descendants");
    current=take(tree->snapshots());
    const auto keep=std::ranges::find_if(current,[](const auto& node){return node.text=="Keep open"&&node.visible;});
    require(keep!=current.end(),"The keep-open menu item was not visible");
    good(take(tree->find(keep->id)).activate());
    require(!visible_item("Second leaf")&&keep_open_clicks==1&&
            take(widget(tree,"/global-application-menu-popup").snapshot()).opened,
            "A keep-open action retained its sibling submenu or closed its parent");
    current=take(tree->snapshots());
    const auto hover_first=std::ranges::find_if(current,[](const auto& node){return node.text=="First submenu"&&node.visible;});
    require(hover_first!=current.end(),"The first submenu item disappeared before hover navigation");
    good(tree->input({.kind=WidgetInputKind::pointer_move,.x=hover_first->visual_bounds.x+4,.y=hover_first->visual_bounds.y+4}));
    require(visible_item("First leaf"),"Hovering a submenu did not create its contents");
    current=take(tree->snapshots());
    const auto hover_leaf=std::ranges::find_if(current,[](const auto& node){return node.text=="First leaf"&&node.visible;});
    const auto hover_second=std::ranges::find_if(current,[](const auto& node){return node.text=="Second submenu"&&node.visible;});
    require(hover_leaf!=current.end()&&hover_second!=current.end(),"Hover navigation lost its menu items");
    const auto retired_hover_leaf=take(tree->find(hover_leaf->id));
    good(tree->input({.kind=WidgetInputKind::pointer_move,.x=hover_second->visual_bounds.x+4,.y=hover_second->visual_bounds.y+4}));
    require(!retired_hover_leaf.snapshot()&&visible_item("Second leaf"),
            "Hovering a sibling did not replace and retire the previous submenu");
    good(widget(tree,"/global-application-menu-popup").close_popup());
    require(!retired_first_item.snapshot(),"Closing a global menu retained its active items");
    scope->backend_0.global_menu.set_capacity(4);
    scope->backend_0.global_menu.replace({{.id="file",.title="File",.children={
        {.id="one",.title="One"},{.id="two",.title="Two"},{.id="three",.title="Three"},
        {.id="four",.title="Four"},{.id="five",.title="Five"}
    }}});
    (void)take(tree->drawing_snapshot({1999,1080}));
    titleNodes=take(tree->snapshots());
    fileButton=std::ranges::find_if(titleNodes,[](const auto& node) {
        return node.id.ends_with("/global-menu-button") && node.text=="File" && node.visible;
    });
    require(fileButton!=titleNodes.end(),"The File button was lost when its menu was replaced");
    good(take(tree->find(fileButton->id)).activate());
    (void)take(tree->drawing_snapshot({1999,1080}));
    auto visibleRows=take(tree->snapshots());
    const auto more=std::ranges::find_if(visibleRows,[](const auto& node) {return node.text=="More…" && node.visible;});
    require(more!=visibleRows.end(),"A menu taller than its viewport omitted the next page");
    good(take(tree->find(more->id)).activate());
    require(take(widget(tree,"/global-application-menu-popup").snapshot()).opened &&
            scope->backend_0.global_menu_rows.get()[1]->label=="Three",
            "Menu pagination closed the popup or skipped entries");
    good(widget(tree,"/global-application-menu-popup").close_popup());
    scope->backend_0.global_menu_open=[&](const std::string&) {
        auto button=widget(tree,"/global-menu-compact");
        good(widget(tree,"/global-application-menu-popup").open_for(button,0,take(button.snapshot()).bounds.height));
    };
    scope->backend_0.global_menu_compact.set(true);
    (void)take(tree->drawing_snapshot({1999,1080}));
    good(widget(tree,"/global-menu-compact").activate());
    require(scope->backend_0.global_menu_rows.get().size()==1 && scope->backend_0.global_menu_rows.get()[0]->label=="File",
            "The compact global menu did not expose the same categories");
    (void)take(tree->drawing_snapshot({1999,1080}));
    visibleRows=take(tree->snapshots());
    const auto compactFile=std::ranges::find_if(visibleRows,[](const auto& node) {
        return node.kind==WidgetKind::action_surface && node.text=="File" && node.visible;
    });
    if (compactFile==visibleRows.end()) {
        std::string available;
        for (const auto& node:visibleRows) if (node.text=="File" || node.kind==WidgetKind::menu_item)
            available+=" ["+node.id+":"+node.text+":"+(node.visible?"visible":"hidden")+"]";
        throw std::runtime_error("The compact menu category was not visible:"+available);
    }
    good(take(tree->find(compactFile->id)).activate());
    require(take(widget(tree,"/global-application-menu-popup").snapshot()).opened &&
            scope->backend_0.global_menu_rows.get()[0]->label=="One",
            "The compact category did not reveal its commands in the open menu");
    good(widget(tree,"/global-application-menu-popup").close_popup());
    scope->backend_0.global_menu_visible.set(false);
    scope->backend_0.global_menu_compact.set(false);
    std::optional<ii::gui::Widget> previous_context_item;
    for (const auto& [popup_name,label]:{
            std::pair{"/shape-menu","Rectangle bubble"},
            std::pair{"/color-actions","Brush color…"},
            std::pair{"/new-layer-menu","Raster layer"},
            std::pair{"/layer-menu","Duplicate layer"}}) {
        auto popup=widget(tree,popup_name);
        good(popup.open_at(200,120));
        if (previous_context_item)
            require(!previous_context_item->snapshot(),"Replacing a context menu retained its active items");
        (void)take(tree->drawing_snapshot({1999,1080}));
        const auto nodes=take(tree->snapshots());
        const auto found=std::ranges::find_if(nodes,[&](const auto& node){return node.text==label&&node.visible;});
        require(found!=nodes.end(),"A context menu failed to create its active items");
        previous_context_item=take(tree->find(found->id));
    }
    good(widget(tree,"/layer-menu").close_popup());
    require(previous_context_item&&!previous_context_item->snapshot(),"Closing a context menu retained its active items");
    good(widget(tree,"/shape-menu").open_at(200,120));
    require(visible_item("Rectangle bubble"),"A retired context menu did not create new items when reopened");
    good(widget(tree,"/shape-menu").close_popup());
    scope->backend_0.client_titlebar_controls.set(false);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(take(widget(tree,"/application-titlebar").snapshot()).visible &&
            !take(widget(tree,"/native-window-controls-space").snapshot()).visible &&
            !take(widget(tree,"/client-window-controls").snapshot()).visible &&
            take(widget(tree,"/titlebar-drag-region").snapshot()).bounds.x==8 &&
            take(widget(tree,"/titlebar-agent").snapshot()).bounds.x==1501,
            "A tablet must retain the titlebar without desktop window controls");
    scope->backend_0.custom_titlebar_visible.set(false);
    (void)take(tree->drawing_snapshot({1999,1080}));
    require(!take(widget(tree,"/application-titlebar").snapshot()).visible &&
            take(widget(tree,"/export").snapshot()).visible,
            "System-chrome hosts must retain their original toolbar actions");
    scope->backend_0.notification_message.set("Document could not be opened");
    auto notice=widget(tree,"/status-notice");
    good(notice.open_at(1999-360-16,16));
    (void)take(tree->drawing_snapshot({1999,1080}));
    const auto noticeBounds=take(notice.snapshot()).bounds;
    require(noticeBounds.x>1500 && noticeBounds.y<40 &&
            take(take(notice.popup_content("notification-message")).snapshot()).text=="Document could not be opened",
            "The upper-right error notification did not show its bound message");
    good(take(notice.popup_content("dismiss-notification")).activate());
    require(invoked==congregation::ui::Action::close_notice,"The notification close control did not dispatch dismissal");
    good(notice.close_popup());
    good(host.clear_content());scope.reset();tree->close();
}
void animated_brush_popover() {
    using namespace std::chrono_literals;
    using View=lvui_generated::IndependentMainView;
    ii::runtime::EventLoop events;ii::runtime::FrameLoop frames{events};
    ii::gui::detail::WidgetFrameHooks hooks;
    hooks.frames=[&]()->ii::core::Result<ii::runtime::FrameLoop*>{return &frames;};
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();},
        ii::gui::WidgetAppearance{},std::move(hooks));
    auto host=take(tree->content_host({},"motion-host",{800,600}));
    auto model=std::make_shared<congregation::ui::EditorColor>();std::shared_ptr<View::Scope> scope;
    good(host.set_content([&](auto& builder){return View::build(builder,{},[&](auto& view){
        view.backend_0.set_color_model(model);
    },&scope);}));
    (void)take(tree->drawing_snapshot({800,600}));
    auto origin=widget(tree,"/brush"),popup=widget(tree,"/brush-popup");
    const auto open=[&]{good(popup.open_for(origin,0,take(origin.snapshot()).bounds.height));};
    auto start=ii::runtime::Clock::now();open();(void)frames.step(start+1h);
    good(popup.close_popup());(void)frames.step(start+2h);open();start+=2h;(void)frames.step(start+80ms);
    const auto entering=take(tree->drawing_snapshot({800,600}));const auto bounds=take(popup.snapshot()).bounds;
    require(std::ranges::any_of(entering.overlays,[&](const auto& layer){return layer.backdrop&&layer.shadow&&
        layer.backdrop->bounds==bounds&&layer.backdrop->underlay&&layer.backdrop->border_width==1&&
        layer.content_transform.scale<1&&std::abs(layer.content_transform.opacity-.5)<.01;}),
        "The Congregation brush popover did not animate its complete LVUI material");
    (void)frames.step(start+500ms);good(popup.close_popup());(void)frames.step(start+575ms);
    const auto exiting=take(tree->drawing_snapshot({800,600}));
    require(take(popup.snapshot()).exiting&&std::ranges::any_of(exiting.overlays,[&](const auto& layer){
        return layer.backdrop&&layer.shadow&&layer.backdrop->bounds==bounds&&layer.backdrop->underlay&&
            layer.content_transform.opacity>0&&layer.content_transform.opacity<1;
    }),"The Congregation brush popover lost its material during exit");
    good(host.clear_content());scope.reset();tree->close();
}
}

int main() {
    custom_titlebar();
    animated_brush_popover();
    using View=lvui_generated::IndependentMainView;
    auto model=std::make_shared<congregation::ui::EditorColor>();
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"host",{800,600}));
    std::shared_ptr<View::Scope> scope;
    congregation::ui::Action invoked=congregation::ui::Action::quit;
    good(host.set_content([&](auto& builder) {
        return View::build(builder,{},[&](auto& view) {
            view.backend_0.set_color_model(model);
            view.backend_0.perform=[&](auto action){invoked=action;};
        },&scope);
    }));
    (void)take(tree->drawing_snapshot({800,600}));
    auto purge_confirmation = widget(tree, "/purge-histories-confirmation");
    scope->backend_0.purge_histories_confirmation.set(true);
    (void)take(tree->drawing_snapshot({800,600}));
    require(take(purge_confirmation.snapshot()).opened, "History purge did not request confirmation");
    good(take(purge_confirmation.popup_content("purge-histories-confirmation.action-1")).activate());
    require(invoked == congregation::ui::Action::cancel_purge_histories,
            "History purge cancel did not reach its owner");
    scope->backend_0.purge_histories_confirmation.set(false);
    scope->backend_0.purge_histories_confirmation.set(true);
    (void)take(tree->drawing_snapshot({800,600}));
    good(take(purge_confirmation.popup_content("purge-histories-confirmation.action-0")).activate());
    require(invoked == congregation::ui::Action::confirm_purge_histories,
            "History purge confirmation did not reach its owner");
    scope->backend_0.purge_histories_confirmation.set(false);
    scope->backend_0.needs_license.set(true);
    const auto gated=take(tree->drawing_snapshot({800,600}));
    const auto workspace=widget(tree,"/workspace-screen");
    const auto open=widget(tree,"/open");
    require(take(workspace.snapshot()).visible&&take(open.snapshot()).input_blocked,
            "Activation hid the workspace or left its controls interactive");
    require(std::ranges::count_if(gated.overlays,[&](const auto& layer){
        return std::ranges::any_of(layer.panels,[&](const auto& panel){
            return panel.bounds==gated.viewport && panel.top.red==0 && panel.top.green==0 &&
                   panel.top.blue==0 && std::abs(panel.top.alpha-.48)<.001;
        });
    })==1,"Activation did not paint a single 48 percent window scrim");
    good(tree->input({.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::escape}));
    require(take(widget(tree,"/activation").snapshot()).opened,"Escape closed the required activation");
    auto activate=widget(tree,"/activate");
    good(activate.activate());
    require(invoked==congregation::ui::Action::restore_license,"Activation action was not connected");
    scope->backend_0.needs_license.set(false);
    (void)take(tree->drawing_snapshot({800,600}));
    require(!take(open.snapshot()).input_blocked,"Successful activation did not restore workspace input");
    auto origin=widget(tree,"/brush");
    auto brush_popup=widget(tree,"/brush-popup");
    good(brush_popup.open_for(origin,0,take(origin.snapshot()).bounds.height));
    const auto brush_frame=take(tree->drawing_snapshot({800,600}));
    const auto popup_bounds=take(brush_popup.snapshot()).bounds;
    const ii::gui::Rect underlay_bounds{popup_bounds.x-16,popup_bounds.y-16,popup_bounds.width+32,popup_bounds.height+32};
    const auto blue_accent=[&](const auto& material){
        const auto image=material.underlay;const auto extent=material.underlay_bounds;
        const auto x=std::min(image->width()-1,unsigned((popup_bounds.x+popup_bounds.width/2-extent.x)*image->width()/extent.width));
        const auto y=std::min(image->height()-1,unsigned((popup_bounds.y+popup_bounds.height/2-extent.y)*image->height()/extent.height));
        const auto at=(std::size_t(y)*image->width()+x)*4;const auto rgba=image->rgba();
        return rgba[at+3]>0&&rgba[at+2]>rgba[at];
    };
    require(std::ranges::any_of(brush_frame.overlays,[&](const auto& layer){return layer.backdrop&&layer.shadow&&
        layer.backdrop->bounds==popup_bounds&&layer.backdrop->blur_radius==16&&layer.backdrop->border_width==1&&
        layer.backdrop->underlay&&layer.backdrop->underlay_bounds==underlay_bounds&&!layer.backdrop->underlay_tint&&
        blue_accent(*layer.backdrop)&&
        std::abs(layer.backdrop->inner_highlight_opacity-.14)<.0001&&layer.backdrop->inner_highlight_offset_y==1&&
        layer.shadow->blur_radius==24&&layer.shadow->bounds.y==popup_bounds.y+8;}),
        "Brush popover did not use the common LVUI glass material");
    require(take(brush_popup.snapshot()).bounds.width==340&&
            take(widget(tree,"/pressure-curve").snapshot()).bounds.width==316,
            "Brush popover did not preserve its content width and padding");
    auto scroll=widget(tree,"/brush-scroll");
    auto scroll_snapshot=take(scroll.snapshot());
    if(scroll_snapshot.bounds.height!=550||scroll_snapshot.content_height<=0)
        throw std::runtime_error("Brush popover viewport="+std::to_string(scroll_snapshot.bounds.height)+
                                 " content="+std::to_string(scroll_snapshot.content_height));
    for(const auto* name:{"/brush-size-popup","/brush-flow-popup","/brush-opacity-popup",
                          "/brush-hardness-popup","/brush-spacing-popup","/brush-spacing-ratio-popup",
                          "/brush-stabilizer-popup"})
        require(take(widget(tree,name).snapshot()).bounds.height==22,
                "Brush popover did not use the common Mini slider");
    good(scroll.set_scroll_offset(10000));
    auto last=take(widget(tree,"/pressure-maximum-label").snapshot());
    scroll_snapshot=take(scroll.snapshot());
    require(last.visible&&last.bounds.y+last.bounds.height<=scroll_snapshot.bounds.y+scroll_snapshot.bounds.height+.01,
            "Brush pressure controls remained clipped after scrolling");
    auto curve=take(widget(tree,"/pressure-curve").snapshot()).bounds;
    int pressure_events=0;
    scope->backend_0.pressure_input=[&](const ii::gui::WidgetInput& event)->ii::core::Result<bool>{
        if(event.kind==ii::gui::WidgetInputKind::pointer_down||event.kind==ii::gui::WidgetInputKind::pointer_up){
            require(std::abs((event.x-curve.x)-curve.width/2)<.01&&
                    std::abs((event.y-curve.y)-curve.height/2)<.01,
                    "Scrolled pressure input used incorrect coordinates");
            ++pressure_events;
        }
        return true;
    };
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,.x=curve.x+curve.width/2,.y=curve.y+curve.height/2}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,.x=curve.x+curve.width/2,.y=curve.y+curve.height/2}));
    require(pressure_events==2,"Scrolled pressure curve lost its pointer input");
    good(scroll.set_scroll_offset(0));
    auto flow=take(widget(tree,"/brush-flow-popup").snapshot()).bounds;
    const auto old_flow=scope->backend_0.flow.get();
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_down,.x=flow.x+flow.width*.7,.y=flow.y+flow.height/2}));
    good(tree->input({.kind=ii::gui::WidgetInputKind::pointer_up,.x=flow.x+flow.width*.7,.y=flow.y+flow.height/2}));
    require(scope->backend_0.flow.get()!=old_flow,"Brush slider did not update its viewmodel after scrolling was introduced");
    good(brush_popup.close_popup());
    auto text_popup=widget(tree,"/text-popup");
    good(text_popup.open_for(origin,0,take(origin.snapshot()).bounds.height));
    (void)take(tree->drawing_snapshot({800,600}));
    require(take(text_popup.snapshot()).bounds.width==320&&
            take(widget(tree,"/text-value").snapshot()).bounds.width==296,
            "Text popover did not preserve its content width and padding");
    good(text_popup.close_popup());
    auto layer_menu = widget(tree, "/new-layer-menu");
    std::optional<congregation::native::NewLayerType> requested_layer;
    scope->backend_0.new_layer_requested = [&](auto type) { requested_layer = type; };
    good(layer_menu.open_for(origin, 0, take(origin.snapshot()).bounds.height));
    require(take(layer_menu.snapshot()).opened, "New layer context menu did not open");
    for (const auto& option : congregation::native::new_layer_options()) {
        requested_layer.reset();
        if (!take(layer_menu.snapshot()).opened)
            good(layer_menu.open_for(origin, 0, take(origin.snapshot()).bounds.height));
        auto item = widget(tree, "/new-layer-" + std::string(option.id));
        auto activated = item.activate();
        if (!activated) throw std::runtime_error("Layer menu item " + std::string(option.id) + ": " + activated.error().message);
        require(requested_layer == option.type, "New layer menu dispatched the wrong layer type");
    }
    if (take(layer_menu.snapshot()).opened) good(layer_menu.close_popup());
    good(model->set_color({.2,.4,.6,.5}));
    require(scope->backend_0.current_color.get()==ii::gui::WidgetColor{.2,.4,.6,.5},
            "Main backend did not observe its shared color");
    auto editor=widget(tree,"/color-editor");
    require(take(editor.snapshot()).accessibility_description=="#33669980",
            "Main color surface did not follow an external color change");
    auto color_source=model->source();
    auto edited=color_source->edit(lvui::ColorSurfaceKind::wheel,{.75,.5},color_source->revision());
    require(bool(edited),"Color surface did not accept an edit");
    scope->backend_0.color_edited({});
    require(scope->backend_0.color_revision.get()==static_cast<std::int64_t>(*edited) &&
                scope->backend_0.current_color.get()==model->current(),
            "Main did not publish a color-surface edit");
    auto graph=scope->native_lifetime.lock();
    require(graph && take(graph->failures()).empty(),"Main has an unresolved reactive binding failure");
    std::weak_ptr<View::Scope> weak=scope;
    good(host.clear_content());scope.reset();graph.reset();
    require(weak.expired(),"Main retained its retired scope");
    tree->close();
}

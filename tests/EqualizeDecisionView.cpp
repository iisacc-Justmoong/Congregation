#include <Application/MainWindow.h>
#include <Application/ObjectMaskTicket.h>
namespace ii::gui { struct TextInputRevision; }
#include <iiGUI/WidgetState.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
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
ii::gui::Widget widget(const std::shared_ptr<ii::gui::detail::WidgetState>& tree,std::string_view suffix) {
    const auto nodes=take(tree->snapshots());
    const auto found=std::ranges::find_if(nodes,[&](const auto& node) { return node.id.ends_with(suffix); });
    if (found==nodes.end()) throw std::runtime_error("Equalize decision widget missing: "+std::string(suffix));
    return take(tree->find(found->id));
}
}

// This exercises the LVUI view model headlessly. It never opens a native app
// window and the test owns all widget state and decision callbacks.
int main(int argc,char** argv) {
    check(argc==2,"View resources required");
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) { task(); });
    auto host=take(tree->content_host({},"host",{1200,720}));
    congregation::native::MainWindow window; window.set_assets(argv[1]);
    congregation::ui::EditorBackend* model=nullptr;
    auto action=congregation::ui::Action::quit;
    good(host.set_content([&](auto& builder) {
        return window.build_content(builder,{},[&](auto& scope) {
            model=&scope.backend_0;
            model->perform=[&](auto value) { action=value; model->equalize_selection_open.set(false); };
        });
    }));
    check(model!=nullptr,"The Equalize view model was not bound");
    model->licensed.set(true); model->needs_license.set(false);
    using congregation::ui::Action;
    for (const auto& choice : {std::pair{".action-0",Action::equalize_selected_area},
                               std::pair{".action-1",Action::equalize_entire_layer},
                               std::pair{".action-2",Action::cancel_equalize}}) {
        model->equalize_selection_open.set(true);
        (void)take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/equalize-selection-confirmation").snapshot()).opened,
              "The Equalize decision did not open");
        action=Action::quit;
        good(widget(tree,std::string("/equalize-selection-confirmation")+choice.first).activate());
        check(action==choice.second,"The Equalize decision was routed incorrectly");
    }
    using namespace congregation::native;
    ObjectMaskTicket initial{{"document",7,9,3,{},{{0,0},{10,10}}},"layer"};
    auto current=initial;
    check(object_mask_ticket_is_current(initial,current,false),"An unchanged decision must remain valid");
    ++current.selection.revision;
    check(!object_mask_ticket_is_current(initial,current,false),"A changed document must invalidate the decision");
    current=initial; ++current.selection.frame;
    check(!object_mask_ticket_is_current(initial,current,false),"A changed frame must invalidate the decision");
    current=initial; current.layer_id="other";
    check(!object_mask_ticket_is_current(initial,current,false),"A changed layer must invalidate the decision");
    check(!object_mask_ticket_is_current(initial,initial,true),"An active interaction must invalidate the decision");
}

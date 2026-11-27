#include <Shared/ScopedWidgetMount.h>
#include <iiGUI/WidgetState.h>

#include <memory>
#include <stdexcept>
#include <utility>

namespace {
template<class T> T take(ii::core::Result<T> value) {
    if (!value) throw std::runtime_error(value.error().message);
    return std::move(*value);
}
void good(ii::core::Result<void> value) {
    if (!value) throw std::runtime_error(value.error().message);
}
}

// A menu that builds its content while opening still appears above its anchor.
int main() {
    using namespace ii::gui;
    auto tree=std::make_shared<detail::WidgetState>([](ii::runtime::Task task){task();});
    Widget root,anchor,menu;
    good(tree->construct([&](WidgetBuilder& builder)->ii::core::Result<void>{
        root=take(builder.absolute_stack({},"root",{600,600}));
        anchor=take(builder.button(root,"anchor",{.text="Add"}));
        good(anchor.set_frame({100,300,80,24}));
        menu=take(builder.popover(root,"menu",{.width=180,.height=2,.padding=0,.menu_exclusive=true},
            {.opened=[&]{good(menu.set_popover_options({.width=180,.height=160,.padding=0,.menu_exclusive=true}));}}));
        return {};
    }));
    good(tree->activate_paint_view());
    (void)take(tree->drawing_snapshot({600,600}));
    good(congregation::native::open_new_layer_popup(root,menu,anchor));
    const auto popup=take(menu.snapshot()).visual_bounds;
    const auto target=take(anchor.snapshot()).visual_bounds;
    if (popup.height<159 || popup.y+popup.height>target.y+.01)
        throw std::runtime_error("A dynamically sized new-layer menu was not positioned above its anchor");
    tree->close();
}

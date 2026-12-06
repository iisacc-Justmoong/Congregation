#include "Workspace/GlobalApplicationMenu.h"
#include <iiGUI/Desktop.h>
#include <iiGUI/Host.h>
#include <stdexcept>
#include <string>

static void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    using ii::gui::HostBackend;
    using congregation::ui::windowed_global_application_menu;
    require(!windowed_global_application_menu(HostBackend::cocoa),"macOS must retain its system menu");
    require(windowed_global_application_menu(HostBackend::win32),"Windows requires the window menu");
    require(windowed_global_application_menu(HostBackend::x11),"X11 cannot assume a system menu service");
    require(windowed_global_application_menu(HostBackend::wayland),"Wayland requires the window menu");
    require(windowed_global_application_menu(HostBackend::uikit) &&
            windowed_global_application_menu(HostBackend::android),"tablet window menus regressed");
    require(!windowed_global_application_menu(HostBackend::web) &&
            !windowed_global_application_menu(HostBackend::none),"unsupported hosts expose a menu");
    int invoked=0;
    std::vector<ii::gui::AppMenuItem> input{
        {.id="file",.title="File",.children={
            {.id="open",.title="Open",.checked=true,.triggered=[&]{++invoked;}},
            {.separator=true},
            {.id="disabled",.title="Unavailable",.enabled=false},
            {.id="export",.title="Export",.children={{.id="png",.title="PNG",.checked=true,.triggered=[&]{++invoked;}}}},
        }},
        {.id="help",.title="Help",.children={{.id="about",.title="About",.enabled=false}}}
    };
    congregation::ui::GlobalApplicationMenu menu;
    menu.replace(input);
    const auto &heads=menu.heads.get();
    require(heads.size()==2 && heads[0]->label=="File" && heads[1]->label=="Help","top-level order changed");
    const auto &rows=heads[0]->children;
    require(rows.size()==4 && rows[1]->separator && !rows[2]->enabled && rows[3]->has_children,
            "menu structure or command state changed");
    require(rows[3]->checked_children && rows[3]->children[0]->checked &&
            rows[3]->children[0]->check_icon=="checkmark" &&
            !rows[2]->checked && rows[2]->check_icon.empty(),
            "the LVUI projection lost native menu checkmarks");
    rows[0]->activate();
    rows[2]->activate();
    rows[3]->children[0]->activate();
    require(invoked==2,"enabled commands or disabled state were not preserved");
    require(rows[0]->id!=rows[1]->id && rows[1]->id!=rows[2]->id,"rows require stable unique keys");
    require(menu.select("file") && menu.rows.get().size()==4,"selecting File did not expose its rows");
    require(menu.checked_rows.get(),"A checked direct menu row must reserve the checkmark slot");
    require(!menu.select("missing") && menu.rows.get().size()==4,"an unknown menu replaced the visible rows");
    menu.opened();
    require(menu.active_rows.get().size()==4,"Opening did not create the active row generation");
    rows[3]->open_children();
    require(rows[3]->submenu_content.active.get(),"The submenu activation fixture did not open");
    std::vector<std::size_t> generations;
    auto observation=menu.active_rows.observe([&](const auto& values,std::uint64_t){generations.push_back(values.size());});
    menu.show_all();
    require(!menu.checked_rows.get(),"Compact category choices must not inherit a previous page's checkmark slot");
    require(!rows[3]->submenu_content.active.get(),"Changing categories retained an old submenu activation");
    require(rows[3]->active_children.get().empty() && menu.active_rows.get().size()==2,
            "Changing categories retained child rows or missed the new active rows");
    require(generations==std::vector<std::size_t>{0,2},"The previous menu rows were not retired before their replacement");
    menu.closed();
    require(menu.active_rows.get().empty(),"Closing retained the active row generation");
    require(menu.rows.get().size()==2,"compact menu lost categories");
    menu.rows.get()[0]->activate();
    require(menu.rows.get().size()==4 && menu.rows.get()[0]->label=="Open",
            "a compact category did not open its commands");
    menu.set_capacity(4);
    std::vector<ii::gui::AppMenuItem> many{{.id="long",.title="Long",.children={
        {.id="one",.title="One"},{.id="two",.title="Two"},{.id="three",.title="Three"},
        {.id="four",.title="Four"},{.id="five",.title="Five"}
    }}};
    menu.replace(many);
    require(menu.select("long") && menu.rows.get().size()==3 && menu.rows.get()[2]->keep_open,
            "a long menu did not offer a next page");
    menu.rows.get().back()->activate();
    require(menu.rows.get()[0]->keep_open && menu.rows.get()[1]->label=="Three" && menu.rows.get()[2]->label=="Four",
            "menu pagination skipped or reordered entries");
    menu.rows.get().front()->activate();
    require(menu.rows.get().front()->label=="One","the previous page was not restored");
    input[0].children[3].children[0].checked=false;
    menu.replace(input);
    const auto& unchecked=menu.heads.get()[0]->children[3];
    require(!unchecked->checked_children && !unchecked->children[0]->checked &&
            unchecked->children[0]->check_icon.empty(),
            "replacing a menu must remove a cleared checkmark and its icon slot");
}

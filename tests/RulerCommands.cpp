#include <Application/RulerCommands.h>
#include <stdexcept>
using namespace congregation::native;
using namespace ii::command;
using namespace ii::gui;
static void check(bool value, const char* why) { if (!value) throw std::runtime_error(why); }
int main() {
    Registry registry;
    const auto descriptor = rulers_command();
    check(descriptor.id == "view-rulers" && descriptor.title == "Rulers", "stable existing menu identity");
    check(register_rulers_command(registry), "register Rulers");
    auto menu = resolve_rulers_menu(registry, true);
    WidgetInput input{.kind=WidgetInputKind::key_down,.key=WidgetKey::character,.text="R",.meta=true};
    auto key = resolve_rulers_shortcut(registry,input,true);
    check(menu.status==Status::ok && key.status==Status::ok && menu.matches.size()==1 && key.matches.size()==1,
          "menu and keyboard resolve");
    check(menu.matches[0].command_id==descriptor.id && key.matches[0].command_id==menu.matches[0].command_id &&
          key.matches[0].target==menu.matches[0].target,"same command and target");
    input.meta=false; input.control=true;
    check(resolve_rulers_shortcut(registry,input,true).status==Status::ok,"Control+R");
    input.text_input_active=true;
    check(resolve_rulers_shortcut(registry,input,true).status!=Status::ok,"text focus retains keyboard input");
    input.text_input_active=false; input.shift=true;
    check(resolve_rulers_shortcut(registry,input,true).status!=Status::ok,"Shift+R remains available for symmetry");
    input.shift=false; input.kind=WidgetInputKind::key_up;
    check(resolve_rulers_shortcut(registry,input,true).status!=Status::ok,"release is not a command");
    check(resolve_rulers_menu(registry,false).status==Status::disabled,"unavailable editor does not dispatch");
    Command unrelated=descriptor; unrelated.id="view-unrelated"; unrelated.shortcuts={{.key="x",.control=true}};
    Request add_unrelated; add_unrelated.operation=Operation::add; add_unrelated.command=unrelated;
    check(registry.execute(add_unrelated).status==Status::ok,"register unrelated command");
    input.text="x"; input.kind=WidgetInputKind::key_down;
    check(resolve_rulers_shortcut(registry,input,true).status==Status::not_found,"other commands never execute Rulers");
    input.text="r";
    Command collision=descriptor; collision.id="view-other";
    Request add; add.operation=Operation::add; add.command=collision;
    check(registry.execute(add).status==Status::ok,"register collision");
    input.kind=WidgetInputKind::key_down;
    check(resolve_rulers_shortcut(registry,input,true).status==Status::conflict,"ambiguous shortcut must not dispatch");
}

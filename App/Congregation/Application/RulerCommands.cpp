#include "RulerCommands.h"
#include <utility>
namespace congregation::native {

ii::command::Command rulers_command() {
    // The application owns the stable identity, target mapping and platform key translations.
    return {.id="view-rulers", .title="Rulers", .keywords={"ruler", "measurement"},
            .conditions={{"editor.available", true}}, .routes={{"", "main-editor", {}}},
            .shortcuts={{.key="r",.meta=true}, {.key="r",.control=true}, {.key="r",.control=true,.meta=true}},
            .placements={{"menu", "View", 0}}};
}
bool register_rulers_command(ii::command::Registry& registry) {
    ii::command::Request request;
    request.operation = ii::command::Operation::add;
    request.command = rulers_command();
    return registry.execute(request).status == ii::command::Status::ok;
}
ii::command::Result resolve_rulers_menu(ii::command::Registry& registry, bool available) {
    ii::command::Request request;
    request.operation = ii::command::Operation::resolve;
    request.id = rulers_command().id;
    request.context.facts = {{"editor.available", available}};
    return registry.execute(request);
}
ii::command::Result resolve_rulers_shortcut(ii::command::Registry& registry, const ii::gui::WidgetInput& event, bool available) {
    if (event.kind != ii::gui::WidgetInputKind::key_down || event.key != ii::gui::WidgetKey::character || event.text_input_active)
        return {.status=ii::command::Status::not_found};
    ii::command::Request request;
    request.operation = ii::command::Operation::resolve_shortcut;
    request.shortcut = {event.text, event.control, event.alt, event.shift, event.meta};
    request.context.facts = {{"editor.available", available}};
    auto result = registry.execute(request);
    if (result.status == ii::command::Status::ok &&
        (result.matches.size() != 1 || result.matches.front().command_id != rulers_command().id))
        return {.status=ii::command::Status::not_found};
    return result;
}
}

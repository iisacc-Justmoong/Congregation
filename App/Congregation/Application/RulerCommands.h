#pragma once
#include <iiCommandRegistry>
#include <iiGUI/NativeWidgets.h>

namespace congregation::native {
// Application metadata is shared by menu projection and registry registration.
[[nodiscard]] ii::command::Command rulers_command();
// The host owns the registry and must serialize its lifetime and all access.
[[nodiscard]] bool register_rulers_command(ii::command::Registry& registry);
// Menu and keyboard adapters return the same opaque host target without invoking it.
[[nodiscard]] ii::command::Result resolve_rulers_menu(ii::command::Registry& registry, bool available);
[[nodiscard]] ii::command::Result resolve_rulers_shortcut(ii::command::Registry& registry, const ii::gui::WidgetInput& event, bool available);
}

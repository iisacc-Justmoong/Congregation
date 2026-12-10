#pragma once

#include <iiGUI>
#include <functional>

namespace congregation::native {

// Orchestrate a focused text cut using explicitly supplied owner-thread ports.
// The snapshot and callbacks are borrowed only for this synchronous call.
// A clipboard failure is returned before any text event is delivered; iiGUI's
// text revision on the event protects against changes during clipboard access.
// False means the focused target does not permit a cut and no port was invoked.
[[nodiscard]] ii::core::Result<bool> route_text_cut(
    const ii::gui::WidgetSnapshot&,
    const std::function<ii::core::Result<void>(const ii::gui::ClipboardContent&)>& write,
    const std::function<ii::core::Result<void>(const ii::gui::WidgetInput&)>& deliver);

} // namespace congregation::native

#include <Canvas/SnapSettings.h>
#include <stdexcept>
using namespace congregation::native;

// Settings changes are pure value operations and do not own a GUI or document.
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main() {
    require(!CanvasSnapSettings{}.enabled && CanvasSnapSettings{}.document_bounds,
            "Enabling snapping for the first time must have a usable document-edge target");
    SnapSettingsRequest request{{false, true, false}, SnapSettingsAction::toggle, true};
    auto value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, true, false}, "The master switch lost its targets");
    request = {{false, true, false}, SnapSettingsAction::document_bounds, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, false, true}, "Selecting a target while disabled must select it alone");
    request = {{true, false, true}, SnapSettingsAction::grid, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, true, true}, "A visible target was not toggled");
    request.grid_visible = false;
    require(!SnapSettingsUpdate{}.execute(request), "A hidden grid cannot be selected");
    request = {{true, true, true}, SnapSettingsAction::none, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, false, false}, "None must preserve the master switch");
    request = {{false, false, false}, SnapSettingsAction::all, false};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, false, true, true}, "All must enable every available target");
    request = {{false, true, true, false}, SnapSettingsAction::layers, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, false, false, true},
            "Selecting layers while disabled must clear the other targets");
    request = {{true, true, true, true}, SnapSettingsAction::layers, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, true, true, false},
            "Layer targets must toggle independently");
    request = {{true, true, true, true}, SnapSettingsAction::none, true};
    value = SnapSettingsUpdate{}.execute(request);
    require(value && *value == CanvasSnapSettings{true, false, false, false},
            "None must also clear layer targets");
    request.action = static_cast<SnapSettingsAction>(999);
    require(!SnapSettingsUpdate{}.execute(request), "An unknown setting action must be rejected");
}

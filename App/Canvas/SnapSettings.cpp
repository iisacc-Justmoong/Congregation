#include "SnapSettings.h"
namespace congregation::native {
std::expected<CanvasSnapSettings, std::string_view>
update_snap_settings(const SnapSettingsRequest& request) noexcept {
    auto next = request.current;
    switch (request.action) {
    case SnapSettingsAction::toggle:
        next.enabled = !next.enabled;
        break;
    case SnapSettingsAction::grid:
        if (!request.grid_visible) return std::unexpected("The grid is hidden");
        if (!next.enabled) next = {.enabled=true, .grid=true, .document_bounds=false};
        else next.grid = !next.grid;
        break;
    case SnapSettingsAction::document_bounds:
        if (!next.enabled) next = {.enabled=true, .grid=false, .document_bounds=true};
        else next.document_bounds = !next.document_bounds;
        break;
    case SnapSettingsAction::layers:
        if (!next.enabled) next = {.enabled=true, .grid=false, .document_bounds=false, .layers=true};
        else next.layers = !next.layers;
        break;
    case SnapSettingsAction::all:
        next = {.enabled=true, .grid=request.grid_visible, .document_bounds=true, .layers=true};
        break;
    case SnapSettingsAction::none:
        next.grid = false;
        next.document_bounds = false;
        next.layers = false;
        break;
    default:
        return std::unexpected("Unknown snap setting action");
    }
    return next;
}
std::expected<CanvasSnapSettings, std::string_view>
SnapSettingsUpdate::execute(const SnapSettingsRequest& request) const noexcept {
    return update_snap_settings(request);
}
} // namespace congregation::native

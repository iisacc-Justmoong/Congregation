#pragma once
#include "SnapSolver.h"

namespace congregation::native {
// Each command changes only the detached window preference supplied by its
// caller. Other target types can be added once their data model exists.
enum class SnapSettingsAction { toggle, grid, document_bounds, all, none, layers, slices, guides };

// Visibility is explicit because hidden grid lines are not valid targets.
struct SnapSettingsRequest final {
    CanvasSnapSettings current;
    SnapSettingsAction action;
    bool grid_visible = false;
    // The caller must explicitly grant access to finite-canvas slice targets.
    bool slices_available = false;
    bool guides_available = false;
};

// Return a detached window preference or an error without external effects.
[[nodiscard]] std::expected<CanvasSnapSettings, std::string_view>
update_snap_settings(const SnapSettingsRequest&) noexcept;

// The owner applies the returned value to a window or isolated agent session.
// This stateless operation neither publishes menus nor changes documents.
class SnapSettingsUpdate final {
  public:
    // Unsupported actions and a request to select a hidden grid return an
    // error without modifying caller-owned state; calls are thread-safe.
    [[nodiscard]] std::expected<CanvasSnapSettings, std::string_view>
    execute(const SnapSettingsRequest&) const noexcept;
};
} // namespace congregation::native

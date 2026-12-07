#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace congregation::native {

// Window-local switches. They do not own the document, its history, or any
// guide data; the application serializes changes with canvas input.
struct CanvasSnapSettings final {
    bool enabled = false;
    bool grid = false;
    bool document_bounds = true;
    bool layers = false;
    bool slices = false;
    bool guides = false;
    friend bool operator==(const CanvasSnapSettings&, const CanvasSnapSettings&) = default;
};

// A caller-owned, document-space grid. The solver never retains this value or
// accesses a renderer; its owner supplies the interval used by the visible grid.
struct SnapGrid final {
    double origin = 0;
    double interval = 0;
};

// Borrowed candidate coordinates and screen scale for a single independent
// axis. The caller keeps each span alive and serializes changes until return.
struct SnapAxis final {
    std::span<const double> anchors;
    std::span<const double> targets;
    std::optional<SnapGrid> grid;
    double pixels_per_unit = 1;
};

// All state, geometry and work authority are explicit. A disabled request is
// an unchanged success, even when geometry is temporarily unavailable.
struct SnapRequest final {
    bool enabled = false;
    bool temporarily_disabled = false;
    double tolerance_pixels = 0;
    std::size_t maximum_comparisons = 0;
    SnapAxis horizontal;
    SnapAxis vertical;
};

// A detached translation; matched flags distinguish a zero-distance match
// from an axis for which no target was close enough.
struct SnapSolution final {
    double x = 0;
    double y = 0;
    bool matched_x = false;
    bool matched_y = false;
};

// Resolve one bounded request without retaining inputs or accessing resources.
// Invalid geometry or exhausted work authority returns an error atomically.
[[nodiscard]] std::expected<SnapSolution, std::string_view>
resolve_snap(const SnapRequest&) noexcept;

// Calculate one bounded, deterministic two-axis adjustment without mutation,
// allocation, external access or retained references. Instances have no state
// and may be used concurrently with independently owned immutable requests.
class SnapSolver final {
  public:
    // Invalid geometry or an exhausted comparison budget returns an error and
    // publishes no partial result. All inputs must remain alive until return.
    [[nodiscard]] std::expected<SnapSolution, std::string_view>
    execute(const SnapRequest& request) const noexcept;
};
} // namespace congregation::native

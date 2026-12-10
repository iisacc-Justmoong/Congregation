#include "SnapSolver.h"
#include <cmath>
#include <limits>

namespace congregation::native {
namespace {
// One detached axis result. A zero translation can still represent an exact
// match; no caller-owned geometry or state is modified while finding it.
struct AxisSolution final {
    double translation = 0;
    bool matched = false;
};

// Validate both the bounded work and every supplied coordinate before a
// result is returned. Equal-distance ties retain caller-provided order, with
// explicit targets ahead of the grid. The budget is shared across both axes.
std::expected<AxisSolution, std::string_view>
solve_axis(const SnapAxis& axis, double tolerance, std::size_t& remaining) noexcept {
    if (!std::isfinite(axis.pixels_per_unit) || axis.pixels_per_unit <= 0)
        return std::unexpected("Invalid screen scale");
    if (axis.anchors.size() > remaining || axis.targets.size() > remaining)
        return std::unexpected("Snap comparison budget exceeded");
    if (axis.grid && (!std::isfinite(axis.grid->origin) ||
                      !std::isfinite(axis.grid->interval) || axis.grid->interval <= 0))
        return std::unexpected("Invalid grid geometry");
    if (axis.grid && axis.targets.size() == std::numeric_limits<std::size_t>::max())
        return std::unexpected("Snap comparison budget exceeded");
    const auto candidates = axis.targets.size() + std::size_t(axis.grid.has_value());
    if (!axis.anchors.empty() && candidates > remaining / axis.anchors.size())
        return std::unexpected("Snap comparison budget exceeded");
    remaining -= candidates * axis.anchors.size();
    for (const auto anchor : axis.anchors)
        if (!std::isfinite(anchor)) return std::unexpected("Invalid snap anchor");
    for (const auto target : axis.targets)
        if (!std::isfinite(target)) return std::unexpected("Invalid snap target");

    AxisSolution solution;
    double best = std::numeric_limits<double>::infinity();
    const auto consider = [&](double translation) {
        const auto distance = std::abs(translation) * axis.pixels_per_unit;
        if (distance <= tolerance && (!solution.matched || distance < best)) {
            solution = {translation, true};
            best = distance;
        }
    };
    for (const auto anchor : axis.anchors) {
        for (const auto target : axis.targets) {
            const auto delta = target - anchor;
            if (!std::isfinite(delta)) return std::unexpected("Snap distance exceeds numeric range");
            consider(delta);
        }
        if (axis.grid) {
            const auto relative = anchor - axis.grid->origin;
            if (!std::isfinite(relative)) return std::unexpected("Grid distance exceeds numeric range");
            const auto delta = -std::remainder(relative, axis.grid->interval);
            if (!std::isfinite(delta)) return std::unexpected("Invalid grid distance");
            consider(delta);
        }
    }
    return solution;
}
} // namespace

std::expected<SnapSolution, std::string_view>
resolve_snap(const SnapRequest& request) noexcept {
    if (!request.enabled || request.temporarily_disabled) return SnapSolution{};
    if (!std::isfinite(request.tolerance_pixels) || request.tolerance_pixels < 0)
        return std::unexpected("Invalid snap tolerance");
    auto remaining = request.maximum_comparisons;
    const auto horizontal = solve_axis(request.horizontal, request.tolerance_pixels, remaining);
    if (!horizontal) return std::unexpected(horizontal.error());
    const auto vertical = solve_axis(request.vertical, request.tolerance_pixels, remaining);
    if (!vertical) return std::unexpected(vertical.error());
    return SnapSolution{horizontal->translation, vertical->translation,
                        horizontal->matched, vertical->matched};
}
std::expected<SnapSolution, std::string_view>
SnapSolver::execute(const SnapRequest& request) const noexcept {
    return resolve_snap(request);
}
} // namespace congregation::native

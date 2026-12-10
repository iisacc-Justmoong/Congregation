#pragma once

#include <cmath>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace congregation::native {
// Detached guide coordinates are presentation data. No adjustment or
// document mutation is implied by finding an alignment.
struct SmartGuidePositions final {
    std::optional<double> vertical;
    std::optional<double> horizontal;
};
struct SmartGuideAxis final {
    std::span<const double> anchors;
    std::span<const double> targets;
    double screen_scale = 1;
};
struct SmartGuideRequest final {
    SmartGuideAxis horizontal;
    SmartGuideAxis vertical;
    double tolerance_pixels = 0;
    std::size_t maximum_comparisons = 0;
};

// Find the nearest aligned target on each axis using caller-owned geometry.
// The pixel tolerance and comparison budget are explicit; nonfinite input or
// exhausted work fails atomically. Equal distances keep the first candidate.
[[nodiscard]] inline std::expected<SmartGuidePositions,std::string_view>
resolve_smart_guides(const SmartGuideRequest& request) noexcept {
    if (!std::isfinite(request.tolerance_pixels) || request.tolerance_pixels<0)
        return std::unexpected("Invalid smart guide tolerance");
    std::size_t comparisons=0;
    const auto axis=[&](const SmartGuideAxis& value) -> std::expected<std::optional<double>,std::string_view> {
        if (!std::isfinite(value.screen_scale) || value.screen_scale<=0)
            return std::unexpected("Invalid smart guide scale");
        if (value.anchors.size()>request.maximum_comparisons || value.targets.size()>request.maximum_comparisons)
            return std::unexpected("Smart guide input budget exceeded");
        if (value.targets.size() && value.anchors.size()>(request.maximum_comparisons-comparisons)/value.targets.size())
            return std::unexpected("Smart guide comparison budget exceeded");
        comparisons+=value.anchors.size()*value.targets.size();
        for (const auto target:value.targets)
            if (!std::isfinite(target)) return std::unexpected("Invalid smart guide target");
        double best=std::numeric_limits<double>::infinity();std::optional<double> found;
        for (const auto anchor:value.anchors) {
            if (!std::isfinite(anchor)) return std::unexpected("Invalid smart guide anchor");
            for (const auto target:value.targets) {
                const auto distance=std::abs(target-anchor)*value.screen_scale;
                if (!std::isfinite(distance)) return std::unexpected("Smart guide distance exceeds its numeric range");
                if (distance<=request.tolerance_pixels && distance<best) {best=distance;found=target;}
            }
        }
        return found;
    };
    const auto x=axis(request.horizontal);if (!x) return std::unexpected(x.error());
    const auto y=axis(request.vertical);if (!y) return std::unexpected(y.error());
    return SmartGuidePositions{*x,*y};
}
} // namespace congregation::native

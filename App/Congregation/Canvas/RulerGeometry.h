#pragma once
#include <algorithm>
#include <cmath>

namespace congregation::native {
// Ruler edges are in viewport coordinates; labels remain in canvas pixels.
struct CanvasRulerGeometry final {
    double left, top, width, height, step, step_y;
};

// Project the active canvas rectangle and choose a readable pixel interval.
[[nodiscard]] inline CanvasRulerGeometry canvas_ruler_geometry(
    double x, double y, double scale_x, double scale_y, double origin_x, double origin_y,
    double width, double height) noexcept {
    if (!std::isfinite(scale_x) || scale_x <= 0) scale_x = 1;
    if (!std::isfinite(scale_y) || scale_y <= 0) scale_y = 1;
    const auto interval = [](double scale) {
        const double target = std::max(1.0, 64.0 / scale);
        const double power = std::pow(10.0, std::floor(std::log10(target)));
        const double unit = target / power;
        return (unit <= 1 ? 1 : unit <= 2 ? 2 : unit <= 5 ? 5 : 10) * power;
    };
    return {x + origin_x * scale_x, y + origin_y * scale_y,
            width * scale_x, height * scale_y, interval(scale_x), interval(scale_y)};
}
// Existing square-pixel clients retain the original call and identical steps.
[[nodiscard]] inline CanvasRulerGeometry canvas_ruler_geometry(
    double x, double y, double scale, double origin_x, double origin_y,
    double width, double height) noexcept {
    return canvas_ruler_geometry(x, y, scale, scale, origin_x, origin_y, width, height);
}
}

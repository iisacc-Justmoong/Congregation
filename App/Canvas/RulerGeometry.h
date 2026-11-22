#pragma once
#include <algorithm>
#include <cmath>

namespace congregation::native {
// Ruler edges are in viewport coordinates; labels remain in canvas pixels.
struct CanvasRulerGeometry final {
    double left, top, width, height, step;
};

// Project the active canvas rectangle and choose a readable pixel interval.
[[nodiscard]] inline CanvasRulerGeometry canvas_ruler_geometry(
    double x, double y, double scale, double origin_x, double origin_y,
    double width, double height) noexcept {
    if (!std::isfinite(scale) || scale <= 0) scale = 1;
    const double target = std::max(1.0, 64.0 / scale);
    const double power = std::pow(10.0, std::floor(std::log10(target)));
    const double unit = target / power;
    const double step = (unit <= 1 ? 1 : unit <= 2 ? 2 : unit <= 5 ? 5 : 10) * power;
    return {x + origin_x * scale, y + origin_y * scale,
            width * scale, height * scale, step};
}
}

#pragma once
#include <cmath>
#include <expected>
#include <string>

namespace congregation::native {
// Computes logical view units per document pixel from explicit document and
// display measurements. It owns no state and accesses no window or display;
// the caller is responsible for obtaining measurements from the same output.
// A reported panel size is an estimate until independently calibrated.
struct PhysicalZoomInput final {
    double document_pixels_per_inch=0;
    double display_pixel_height=0;
    double display_height_mm=0;
    double backing_scale=0;
};
[[nodiscard]] inline std::expected<double,std::string> physical_zoom(const PhysicalZoomInput& input) {
    if (!std::isfinite(input.document_pixels_per_inch) || input.document_pixels_per_inch<=0 ||
        !std::isfinite(input.display_pixel_height) || input.display_pixel_height<=0 ||
        !std::isfinite(input.display_height_mm) || input.display_height_mm<=0 ||
        !std::isfinite(input.backing_scale) || input.backing_scale<=0)
        return std::unexpected("Document and display dimensions must be finite and positive");
    const auto result=(input.display_pixel_height/input.display_height_mm)*25.4 /
        input.backing_scale/input.document_pixels_per_inch;
    if (!std::isfinite(result) || result<=0) return std::unexpected("Physical zoom is outside the supported numeric range");
    return result;
}
} // namespace congregation::native

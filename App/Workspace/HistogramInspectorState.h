#pragma once

#include "Document/SelectedContent.h"
#include <iiGUI/Appearance.h>
#include <iiGUI/Image.h>
#include <iiSDKCore>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace congregation::ui {

// Projects the explicit Figma example into an image; it is not document data.
// Keeping the example here lets the LVUI view remain declarative and makes the
// sampled chart replaceable when a real histogram provider becomes available.
class HistogramInspectorBackend final {
    std::shared_ptr<native::SelectedContentContext> selection_;
public:
    explicit HistogramInspectorBackend(ii::gui::WidgetColor ink,
                                       std::shared_ptr<native::SelectedContentContext> selection = {})
        : selection_(std::move(selection)), preview(make_sample(ink)) {}
    // Allow histogram providers to consume the app-owned selection.
    [[nodiscard]] std::shared_ptr<native::SelectedContentContext> selection_context() const { return selection_; }
    ii::core::Observable<std::shared_ptr<const ii::gui::RasterImage>> preview;

    // Reproduces the designed 28-bin example using the supplied LVUI text color.
    [[nodiscard]] static std::shared_ptr<const ii::gui::RasterImage> make_sample(ii::gui::WidgetColor ink) {
        constexpr std::array<unsigned, 28> heights{12,16,23,30,25,33,43,50,59,67,72,64,54,47,55,69,78,84,71,66,56,48,38,28,24,17,12,8};
        constexpr std::uint32_t width = 336, height = 96, bin_width = 10, pitch = 12;
        const auto byte = [](double c) { return std::uint8_t(std::lround(std::clamp(c, 0.0, 1.0) * 255)); };
        const std::array<std::uint8_t, 4> color{byte(ink.red), byte(ink.green), byte(ink.blue), byte(ink.alpha)};
        std::vector<std::uint8_t> rgba(width * height * 4, 0);
        for (std::size_t i = 0; i < heights.size(); ++i) {
            for (std::uint32_t y = height - heights[i]; y < height; ++y) {
                for (std::uint32_t x = i * pitch; x < i * pitch + bin_width; ++x) {
                    const auto offset = (y * width + x) * 4;
                    std::copy(color.begin(), color.end(), rgba.begin() + offset);
                }
            }
        }
        auto result = ii::gui::rgba_image(width, height, std::move(rgba));
        return result ? *result : nullptr;
    }
};

} // namespace congregation::ui

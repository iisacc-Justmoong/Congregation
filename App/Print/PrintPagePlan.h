#pragma once
#include <iiPrint>
#include <iiSharedCanvas>
#include <expected>
#include <optional>
#include <string_view>

namespace congregation::native {
// All geometry is detached caller-owned data. Paper and margins must already
// use the selected device's oriented coordinates; no system resource is read.
// Physical image size is mandatory for actual or percentage scaling and must
// agree with the document's pixel aspect ratio. Fit never guesses a DPI.
struct PrintPagePlanRequest final {
    iiSharedCanvas::CanvasExtent extent;
    iiSharedCanvas::DocumentPixelAspectRatio pixel_aspect;
    ii::print::Size paper;
    ii::print::Margins margins;
    ii::print::Orientation orientation;
    ii::print::Scaling scaling;
    double percent;
    std::optional<ii::print::Size> physical_image_mm;
};

// Return a detached one-page, one-copy ticket. Invalid dimensions, inconsistent
// orientation or unavailable physical size produce an error without mutation.
[[nodiscard]] std::expected<ii::print::Ticket,std::string_view>
plan_print_page(const PrintPagePlanRequest&) noexcept;

// Stateless application entry point: the caller owns inputs and serializes
// any later printer effects. Independent immutable requests are thread-safe.
class PrintPagePlan final {
  public:
    [[nodiscard]] std::expected<ii::print::Ticket,std::string_view>
    execute(const PrintPagePlanRequest&) const noexcept;
};
} // namespace congregation::native

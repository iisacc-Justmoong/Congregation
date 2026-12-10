#include "PrintPagePlan.h"
#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

namespace congregation::native {
namespace {
// This helper inspects one detached scalar; NaN and infinity never enter a
// device layout. It retains no state and has no external effects.
bool positive(double value) noexcept { return std::isfinite(value) && value>0; }
bool nonnegative(double value) noexcept { return std::isfinite(value) && value>=0; }
}
std::expected<ii::print::Ticket,std::string_view>
plan_print_page(const PrintPagePlanRequest& request) noexcept {
    using ii::print::Orientation;
    using ii::print::Scaling;
    const auto& paper=request.paper;
    const auto& margins=request.margins;
    if (request.extent.width<=0 || request.extent.height<=0 || !request.pixel_aspect.numerator ||
        !request.pixel_aspect.denominator || !positive(paper.width) || !positive(paper.height) ||
        !nonnegative(margins.left) || !nonnegative(margins.right) || !nonnegative(margins.top) ||
        !nonnegative(margins.bottom) ||
        (request.orientation!=Orientation::portrait && request.orientation!=Orientation::landscape) ||
        (request.scaling!=Scaling::fit && request.scaling!=Scaling::actual && request.scaling!=Scaling::percent) ||
        (request.scaling==Scaling::percent && !positive(request.percent)))
        return std::unexpected("Invalid print page geometry or scaling");
    if ((request.orientation==Orientation::portrait && paper.width>paper.height) ||
        (request.orientation==Orientation::landscape && paper.width<paper.height))
        return std::unexpected("Paper geometry does not match device orientation");
    const double width=double(request.extent.width)*double(request.pixel_aspect.numerator)/
                       double(request.pixel_aspect.denominator);
    const double height=double(request.extent.height);
    if (!positive(width) || !positive(height)) return std::unexpected("Invalid image aspect ratio");
    ii::print::Size source{width,height};
    if (request.physical_image_mm) {
        source=*request.physical_image_mm;
        if (!positive(source.width) || !positive(source.height))
            return std::unexpected("Invalid physical image size");
        const auto expected=width/height, supplied=source.width/source.height;
        if (!positive(expected) || !positive(supplied) ||
            std::abs(expected-supplied)>std::max(expected,supplied)*1e-9)
            return std::unexpected("Physical image size does not match pixel aspect ratio");
    } else if (request.scaling!=Scaling::fit) {
        return std::unexpected("Physical image size is required for this scaling mode");
    }
    try {
        ii::print::Ticket ticket;
        ticket.paper=paper;ticket.margins=margins;ticket.orientation=request.orientation;
        ticket.scaling=request.scaling;ticket.percent=request.percent;ticket.copies=1;
        ticket.pages.push_back(source);
        // iiPrint validates the oriented printable area and ensures that all
        // placement arithmetic is finite. The host later owns this ticket.
        const auto layout=ii::print::layout(ticket);
        if (layout.error!=ii::print::Error::none || layout.sheets.size()!=1 ||
            layout.sheets.front().placements.size()!=1)
            return std::unexpected("Cannot place one page on the selected paper");
        return ticket;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the print page");
    } catch (...) {
        return std::unexpected("Cannot plan the print page");
    }
}
std::expected<ii::print::Ticket,std::string_view>
PrintPagePlan::execute(const PrintPagePlanRequest& request) const noexcept { return plan_print_page(request); }
} // namespace congregation::native

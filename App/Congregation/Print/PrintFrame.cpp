#include "PrintFrame.h"
#include <exception>
#include <limits>
#include <new>

namespace congregation::native {
std::expected<PreparedPrintFrame, std::string> prepare_print_frame(const PrintFrameRequest& request) {
    using namespace iiSharedCanvas;
    if (request.color_policy != PrintColorPolicy::printer_managed_srgb)
        return std::unexpected("Unsupported print color policy");
    if ((request.opaque_matte_argb >> 24) != 255)
        return std::unexpected("The print media matte must be opaque");
    if (request.document.canvasMode != CanvasMode::Finite || request.frame >= request.document.timeline.frameCount)
        return std::unexpected("Printing requires a finite canvas and a valid frame");
    if (request.region.extent.width <= 0 || request.region.extent.height <= 0)
        return std::unexpected("The print region is empty");
    const auto canvas = canvasRegion(request.document);
    const auto right = std::int64_t(request.region.origin.x) + request.region.extent.width;
    const auto bottom = std::int64_t(request.region.origin.y) + request.region.extent.height;
    if (request.region.origin.x < canvas.origin.x || request.region.origin.y < canvas.origin.y ||
        right > std::int64_t(canvas.origin.x) + canvas.extent.width ||
        bottom > std::int64_t(canvas.origin.y) + canvas.extent.height)
        return std::unexpected("The print region is outside the canvas");
    const auto pixels = std::uint64_t(request.region.extent.width) * std::uint64_t(request.region.extent.height);
    if (pixels > request.maximum_pixels || pixels > std::numeric_limits<std::size_t>::max() / 4)
        return std::unexpected("The print frame exceeds its pixel budget");
    if (request.ticket.pages.size() != 1)
        return std::unexpected("One-copy printing requires exactly one image page");
    try {
        auto ticket = request.ticket;
        ticket.copies = 1;
        auto layout = ii::print::layout(ticket);
        if (layout.error != ii::print::Error::none || layout.sheets.size() != 1 ||
            layout.sheets.front().placements.size() != 1)
            return std::unexpected(layout.message.empty() ? "Cannot plan one print sheet" : layout.message);
        const auto frame = renderFrameRegion(request.document, request.frame, request.region, request.region.extent);
        if (!frame.ok()) return std::unexpected(frame.message.empty() ? "Cannot render the print frame" : frame.message);
        if (frame.pixels.width != request.region.extent.width || frame.pixels.height != request.region.extent.height ||
            frame.pixels.pixels.size() != pixels)
            return std::unexpected("The rendered print frame has inconsistent dimensions");
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(pixels) * 4);
        const auto matte = request.opaque_matte_argb;
        for (std::size_t i = 0; i < frame.pixels.pixels.size(); ++i) {
            const auto source = frame.pixels.pixels[i];
            const auto alpha = (source >> 24) & 0xffU;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const auto shift = unsigned(16 - 8 * channel);
                const auto foreground = (source >> shift) & 0xffU;
                const auto background = (matte >> shift) & 0xffU;
                rgba[i * 4 + channel] = std::uint8_t((foreground * alpha + background * (255 - alpha) + 127) / 255);
            }
            rgba[i * 4 + 3] = 255;
        }
        return PreparedPrintFrame{std::move(layout), request.region.extent, std::move(rgba)};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the print frame");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot prepare the print frame: ") + error.what());
    }
}
std::expected<PreparedPrintFrame, std::string>
PrintFramePreparation::execute(const PrintFrameRequest& request) const {
    return prepare_print_frame(request);
}
} // namespace congregation::native

#pragma once
#include <iiPrint>
#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace congregation::native {
// The caller explicitly chooses device-managed sRGB. Other color handling
// must not be silently substituted before a compatible adapter is available.
enum class PrintColorPolicy { printer_managed_srgb };

// Borrowed document state remains alive and immutable for this call. The
// owner supplies the exact region, paper ticket, opaque media matte and pixel
// budget; no printer, filesystem, global preference or GUI is accessed.
struct PrintFrameRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    ii::print::Ticket ticket;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    PrintColorPolicy color_policy;
};

// A detached single-sheet plan and opaque, row-major RGBA image owned by the
// caller. Submitting it and reporting device outcomes are separate operations.
struct PreparedPrintFrame final {
    ii::print::LayoutResult layout;
    iiSharedCanvas::CanvasExtent extent;
    std::vector<std::uint8_t> rgba;
};

// Prepare one immutable composited frame and physical layout. Invalid input,
// unsupported data or allocation failure returns an error with no document
// changes and no partial output. The caller serializes access to its document.
[[nodiscard]] std::expected<PreparedPrintFrame, std::string>
prepare_print_frame(const PrintFrameRequest&);

// Stateless application API wrapper; instances may be used concurrently when
// callers independently own and serialize their document snapshots.
class PrintFramePreparation final {
  public:
    // Exactly one document page and one physical copy are planned. This method
    // never submits a job or retains the borrowed request and document.
    [[nodiscard]] std::expected<PreparedPrintFrame, std::string>
    execute(const PrintFrameRequest&) const;
};
} // namespace congregation::native

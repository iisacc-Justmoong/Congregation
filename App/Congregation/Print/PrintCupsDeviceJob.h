#pragma once
#include "PrintCupsJob.h"
#include "PrintCupsServer.h"
#include <optional>
#include <string>

namespace congregation::native {
// One explicitly authorized device operation. The owner supplies the server,
// destination choice, immutable document, verified profile, physical sizing
// policy and work limits. All borrowed data remains alive until return.
struct CupsDeviceOneCopyRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    const VerifiedPrintProfile& profile;
    CupsServerSettings server;
    std::string printer_name;
    std::string printer_instance;
    bool use_default_printer;
    std::string title;
    ii::print::Scaling scaling;
    double percent;
    std::optional<ii::print::Size> physical_image_mm;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    std::size_t maximum_pdf_bytes;
    int fallback_orientation;
    std::string fallback_sides;
    bool allow_device_access;
    bool authorize_submission;
    // Optional explicit cancellation state, owned and synchronized externally.
    const std::atomic_bool* stop_requested = nullptr;
};
// The external caller schedules this blocking orchestration and owns the
// document lifetime. It connects only to the supplied server, snapshots and
// validates printer settings, submits at most once, and closes its handles.
// Uncertain outcomes retain any assigned job ID and are never retried.
[[nodiscard]] CupsOneCopyResult execute_cups_device_one_copy(const CupsDeviceOneCopyRequest&);
} // namespace congregation::native

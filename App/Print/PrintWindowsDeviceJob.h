#pragma once
#include "PrintWindowsJob.h"
#include "PrintWindowsPrinter.h"
#include <optional>

namespace congregation::native {
// All inputs, including the selected printer name and authority to use it,
// are supplied explicitly. The owner serializes the borrowed document while
// this potentially blocking operation is executed on a suitable worker.
struct WindowsDeviceOneCopyRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    std::wstring printer_name;
    std::wstring title;
    ii::print::Scaling scaling;
    double percent;
    std::optional<ii::print::Size> physical_image_mm;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    std::size_t maximum_raster_bytes;
    bool allow_device_access;
    bool authorize_submission;
    // Optional cancellation data remains owned and synchronized by the caller.
    const std::atomic_bool* stop_requested = nullptr;
};
// A cleanup attempt does not imply that no physical output occurred. Job ID
// and uncertainty survive both an abort request and device-handle destruction.
struct WindowsDeviceOneCopyResult final {
    WindowsSubmissionStatus status;
    int job_id;
    bool cleanup_attempted;
    bool cleanup_succeeded;
    std::string_view message;
};
// Open only the selected printer, preserve its settings while confirming one
// copy, prepare its physical page, and submit no more than once. The caller
// controls scheduling; no GUI, retry or persistent document change occurs.
[[nodiscard]] WindowsDeviceOneCopyResult execute_windows_device_one_copy(const WindowsDeviceOneCopyRequest&);
} // namespace congregation::native

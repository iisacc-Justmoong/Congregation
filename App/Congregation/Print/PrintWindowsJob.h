#pragma once
#include "PrintFrame.h"
#include "PrintPagePlan.h"
#include "PrintWindowsNative.h"
#include <cstdint>
#include <string>

namespace congregation::native {
// Borrowed immutable document, device and settings for one explicit job. The
// caller owns and serializes their lifetimes, verifies the physical page plan
// and grants submission authority separately. No references are retained.
struct WindowsOneCopyRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    PrintPagePlanRequest page;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    std::size_t maximum_raster_bytes;
    void* device;
    WindowsPrintMetrics metrics;
    std::wstring title;
    bool one_copy_confirmed;
    bool device_layout_verified;
    bool authorize_submission;
    const std::atomic_bool* stop_requested = nullptr;
};
// Prepare one detached image and submit only after all validation succeeds.
// Returns the native job ID for uncertain outcomes; acceptance is not physical
// completion. No automatic retry, settings write or document mutation occurs.
[[nodiscard]] WindowsSubmissionResult execute_windows_one_copy(const WindowsOneCopyRequest&);
} // namespace congregation::native

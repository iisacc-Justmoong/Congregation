#pragma once
#include "PrintWindowsRaster.h"
#include <atomic>
#include <string>
#include <string_view>

namespace congregation::native {
enum class WindowsSubmissionStatus { accepted, uncertain, invalid };
// The device context, title and detached raster are borrowed for one call.
// The caller owns a configured printer DC and must explicitly confirm its
// current DEVMODE contains exactly one copy before authorizing submission.
struct WindowsSubmitRequest final {
    void* device;
    std::wstring title;
    const WindowsPrintRaster& raster;
    WindowsPrintMetrics metrics;
    bool one_copy_confirmed;
    // Optional caller-owned cancellation data, alive and synchronized for the
    // call; the device adapter reads it without invoking an external object.
    const std::atomic_bool* stop_requested = nullptr;
};

// accepted means the spooler accepted the document, not physical completion.
// If cleanup is required, the externally owning driver must explicitly abort
// or close its DC; this routine never silently retries or submits a second job.
// Diagnostic text has static lifetime, independently of the borrowed request.
struct WindowsSubmissionResult final {
    WindowsSubmissionStatus status;
    int job_id;
    bool device_needs_cleanup;
    std::string_view message;
};

// Pure preflight checks all borrowed data and the caller's one-copy decision
// without opening a printer or changing any data. A native adapter separately
// verifies the selected device's current geometry before creating a job.
[[nodiscard]] bool valid_windows_submission(const WindowsSubmitRequest&) noexcept;
} // namespace congregation::native

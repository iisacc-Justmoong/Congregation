#pragma once
#include "PrintDefaults.h"
#include <iiSharedCanvas>
#include <atomic>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {
// Borrowed data must remain immutable until this blocking call returns. An
// empty printer name means the caller explicitly chooses the system default.
// Authorization covers only this single submission and does not grant access
// to a GUI window, persistent settings, or a later automatic retry.
struct DesktopPrintRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    const PrintDefaults& defaults;
    std::span<const std::uint8_t> profile_bytes;
    std::string printer_name;
    std::string title;
    bool allow_system_defaults;
    bool authorize_submission;
    const std::atomic_bool* stop_requested = nullptr;
};
enum class DesktopPrintStatus { accepted, rejected, uncertain, invalid };
// The job ID is retained when the device outcome cannot be determined. The
// diagnostic has static lifetime and does not assert physical completion.
struct DesktopPrintResult final {
    DesktopPrintStatus status;
    int job_id;
    std::string_view message;
};
// One blocking orchestration with no hidden document or device ownership.
// The external caller schedules it, controls data lifetime and cancellation,
// and decides whether and when to report the returned outcome.
[[nodiscard]] DesktopPrintResult execute_desktop_print(const DesktopPrintRequest&);
} // namespace congregation::native

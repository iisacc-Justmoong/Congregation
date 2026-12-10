#pragma once
#include "PrintCupsNative.h"
#include "PrintFrame.h"
#include "PrintPagePlan.h"
#include "PrintProfile.h"
#include <cstdint>
#include <span>
#include <string>

namespace congregation::native {
// Explicit, borrowed inputs for one already chosen CUPS destination. The
// owner verifies that the device settings and the physical page plan agree,
// chooses a verified sRGB profile, and separately authorizes submission. All
// borrowed data and handles must remain alive and serialized until return.
struct CupsOneCopyRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    PrintPagePlanRequest page;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    std::size_t maximum_pdf_bytes;
    const VerifiedPrintProfile* verified_srgb_profile;
    void* connection;
    void* destination;
    void* information;
    std::span<const CupsOption> options;
    std::string title;
    bool device_layout_verified;
    bool authorize_submission;
    const std::atomic_bool* stop_requested = nullptr;
};
// Device acceptance is distinct from physical completion. An uncertain result
// retains a known job identity and must not be automatically retried.
struct CupsOneCopyResult final {
    CupsSubmissionStatus status;
    int job_id;
    // Static diagnostic text remains valid after the request and buffers end.
    std::string_view message;
};
// External orchestration composes the supplied document and submits exactly
// once. Validation failures happen before submission and leave the document,
// preferences and borrowed handles intact. This may block on the device.
[[nodiscard]] CupsOneCopyResult execute_cups_one_copy(const CupsOneCopyRequest&);
} // namespace congregation::native

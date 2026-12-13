#pragma once

#include "SemanticSelection.h"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {

// A borrowed document and caller-selected layer define one finite capture.
// The owner serializes access and supplies limits before starting a worker;
// this value retains no window, document ownership or filesystem authority.
struct ObjectMaskCaptureRequest final {
    const iiSharedCanvas::Document& document;
    std::string_view layer_id;
    iiSharedCanvas::FrameIndex frame = 0;
    iiSharedCanvas::CanvasRegion region;
    std::uint32_t maximum_dimension = 0;
    std::size_t maximum_pixels = 0;
};

// Render exactly the chosen spatial layer against transparency, including its
// transform, opacity, own masks and inherited group masks. Backdrop-dependent
// clipping, blend-if and adjustment layers are rejected instead of reading
// unrelated artwork. The owned RGBA result can be moved to a worker; failure
// leaves the borrowed document unchanged and exposes an explicit error.
[[nodiscard]] std::expected<SemanticSelectionImage,std::string>
capture_object_mask_source(const ObjectMaskCaptureRequest& request);

} // namespace congregation::native

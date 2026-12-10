#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {

// A conservative default bounds user-facing shape insertion; callers of the
// capture API can supply a different explicit budget.
struct CustomShapeGeometryLimits final {
    static constexpr std::size_t paths = 4096;
    static constexpr std::size_t commands = 200000;
    static constexpr std::uint64_t selection_pixels = 64ULL * 1024ULL * 1024ULL;
};

// The document and layer identity are borrowed only for this synchronous call.
// The caller serializes access to them and explicitly supplies both geometry
// budgets; no file, window, shared singleton or system service is accessed.
struct CustomShapeCaptureRequest final {
    const iiSharedCanvas::Document& document;
    std::string_view layer_id;
    iiSharedCanvas::FrameIndex frame = 0;
    std::size_t maximum_paths = 0;
    std::size_t maximum_commands = 0;
};

// The result owns every path and optional Boolean expression. The sampled
// transform maps the captured asset into document coordinates at the requested
// frame; no source layer, document, or file handle is retained.
struct CapturedCustomShape final {
    iiSharedCanvas::VectorAsset asset;
    AffineTransform transform;
};

// Reject unavailable frames, non-vector layers, unclosed or malformed paths,
// nonfinite geometry, invalid sampled transforms and excess work before returning
// an owned snapshot. The document is never changed. Immutable calls may run
// concurrently when the caller guarantees the document lifetime.
[[nodiscard]] std::expected<CapturedCustomShape, std::string>
capture_custom_shape(const CustomShapeCaptureRequest& request);

} // namespace congregation::native

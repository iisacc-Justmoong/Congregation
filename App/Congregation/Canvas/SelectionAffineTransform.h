#pragma once

#include <iiSharedCanvas>
#include <expected>
#include <string>

namespace congregation::native {
// Resample a caller-owned finite selection through the same document-space
// transform as the document. Input remains immutable; output is independent.
// The caller validates bounds, resource limits, synchronization and history.
[[nodiscard]] std::expected<iiSharedCanvas::RasterMask, std::string>
transform_canvas_selection(const iiSharedCanvas::RasterMask& source,
                           const iiSharedCanvas::CanvasAffinePlan& plan);
} // namespace congregation::native

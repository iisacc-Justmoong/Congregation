#pragma once
#include <Document/TransparentBoundsScanner.h>
#include <iiSharedCanvas>
#include <cstddef>
#include <string_view>

namespace congregation::native {
// Synchronous application orchestration: the borrowed document and identifier
// must remain alive and unchanged during the call. The returned region/error
// is independent of them. No document, history or view state is modified.
// The caller supplies the frame, search area and total raster work budget.
[[nodiscard]] iiSharedCanvas::CanvasBoundsResult selected_layer_content_bounds(
    const iiSharedCanvas::Document&, std::string_view layer, iiSharedCanvas::FrameIndex,
    iiSharedCanvas::CanvasRegion search, std::size_t maximum_pixels);
} // namespace congregation::native

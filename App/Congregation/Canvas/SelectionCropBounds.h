#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <string>

namespace congregation::native {

// Borrowed selection data and its document-space domain. Exactly one mask must
// be supplied, and the caller must keep it immutable for the duration of the
// call. maximum_samples bounds CPU work independently of the canvas size.
struct SelectionCropBoundsRequest final {
    iiSharedCanvas::CanvasRegion domain;
    const iiSharedCanvas::RasterMask* dense = nullptr;
    const iiSharedCanvas::TiledMask* tiled = nullptr;
    std::size_t maximum_samples = 64ULL * 1024 * 1024;
};

// Calculate the exact half-open document-space bounds of nonzero selection
// coverage. This stateless query owns no input, changes no document or file,
// and may run concurrently on independently protected masks. An empty,
// inconsistent or over-budget selection returns an explicit error.
[[nodiscard]] std::expected<iiSharedCanvas::CanvasRegion, std::string>
selection_crop_bounds(const SelectionCropBoundsRequest& request);

} // namespace congregation::native

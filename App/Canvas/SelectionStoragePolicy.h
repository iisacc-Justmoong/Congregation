#pragma once

#include <iiSharedCanvas>
#include <cstdint>

namespace congregation::native {

// Decide from detached canvas metadata only. The caller validates the extent;
// this policy does not allocate a mask or mutate a document or history. The
// existing dense-mask capacity is kept here so every producer and the artwork
// owner use the same storage contract.
[[nodiscard]] constexpr bool selection_uses_tiled_storage(
    iiSharedCanvas::CanvasMode mode, iiSharedCanvas::CanvasExtent extent) noexcept {
    constexpr std::uint64_t maximum_dense_selection_pixels = 64ULL * 1024 * 1024;
    return mode == iiSharedCanvas::CanvasMode::Infinite ||
        std::uint64_t(extent.width) * extent.height > maximum_dense_selection_pixels;
}

} // namespace congregation::native

#pragma once

#include "LayerSlicePlan.h"
#include <Serialization/IiscCodec.h>
#include <algorithm>
#include <cstddef>

namespace congregation::native {
// Derive bounded slice work authority from an explicitly supplied session
// memory limit and the SDK's serialization caps. The returned value owns no
// resources, and neither this policy nor its caller retains document state.
[[nodiscard]] inline LayerSliceBudgets layer_slice_work_budget(std::size_t history_bytes) noexcept {
    const iiSharedCanvas::SerializationLimits limits;
    return {std::min<std::uint64_t>(limits.maximumFrames,history_bytes/sizeof(iiSharedCanvas::FrameIndex)),
            std::min<std::uint64_t>(limits.maximumTotalRasterPixels,history_bytes/sizeof(std::uint32_t)),
            std::min<std::size_t>(limits.maximumLayerSlices,history_bytes/sizeof(iiSharedCanvas::LayerBasedSlice)),
            history_bytes/sizeof(iiSharedCanvas::CanvasRegion)};
}
} // namespace congregation::native

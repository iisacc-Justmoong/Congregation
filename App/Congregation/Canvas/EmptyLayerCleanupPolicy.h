#pragma once
#include <Document/EmptyLayerCleanup.h>
#include <Serialization/IiscCodec.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace congregation::native {
// Derive work limits from the document format and the owning session's undo
// budget. The caller controls the budget; this function neither owns nor
// changes a document. A zero budget deliberately authorizes no work.
[[nodiscard]] inline iiSharedCanvas::EmptyLayerCleanupLimits empty_layer_cleanup_limits(std::size_t history_budget)
{
    const iiSharedCanvas::SerializationLimits format;
    return {
        std::min<std::size_t>(format.maximumLayers,history_budget/sizeof(iiSharedCanvas::Layer)),
        std::min<std::size_t>(format.maximumLayerGroups,history_budget/sizeof(iiSharedCanvas::LayerGroup)),
        std::min<std::uint64_t>(format.maximumTotalRasterPixels,history_budget/sizeof(std::uint32_t)),
        std::min<std::uint64_t>(format.maximumTotalKeyframes,history_budget/sizeof(std::uint32_t))
    };
}
} // namespace congregation::native

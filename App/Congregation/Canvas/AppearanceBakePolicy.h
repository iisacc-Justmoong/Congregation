#pragma once
#include <Document/AppearanceBake.h>
#include <Serialization/IiscCodec.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace congregation::native {
// The session grants a bounded share of its existing undo allocation to the
// detached batch. The separate work ceiling limits expensive mask/curve scans.
[[nodiscard]] inline iiSharedCanvas::AppearanceBakeLimits appearance_bake_limits(std::size_t history_budget)
{
    const iiSharedCanvas::SerializationLimits format;
    const auto pixels=std::min<std::uint64_t>(format.maximumTotalRasterPixels,history_budget/(2*sizeof(std::uint32_t)));
    const auto work=pixels>std::numeric_limits<std::uint64_t>::max()/1024 ?
        std::numeric_limits<std::uint64_t>::max() : pixels*1024;
    return {std::min<std::size_t>(format.maximumLayers,history_budget/sizeof(iiSharedCanvas::Layer)),
        std::min<std::uint64_t>(format.maximumFrames,history_budget/sizeof(iiSharedCanvas::RasterAsset)),
        pixels,history_budget/2,work};
}
} // namespace congregation::native

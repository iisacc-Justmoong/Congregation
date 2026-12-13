#pragma once

#include <Layer/RasterLayer.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>

namespace congregation::native {

// The caller chooses the reference matcher's spatial search, cancellation
// granularity and aggregate comparison budget. This value owns no resources;
// changing it has no effect on existing documents or rendered cache entries.
struct SequenceOpticalFlowPolicy final {
    std::uint32_t search_radius=0,patch_radius=0,strip_rows=0;
    std::uint64_t maximum_comparisons=0;
};

// Estimate both dense fields and interpolate detached straight-alpha pixels.
// The two inputs and cancellation callback are borrowed for the call; the
// returned raster is owned by the caller. Pixel and comparison allowances are
// shared with the enclosing composition and are charged before allocation or
// matching. Overlapping strips retain the exact neighborhood of the SDK's
// full-frame matcher. Cancellation is checked between bounded SDK calls;
// failure returns no pixels and never mutates either input. The caller owns
// execution ordering and ensures immutable access to the inputs.
[[nodiscard]] std::expected<RasterLayer,std::string>
interpolate_sequence_optical_flow(const RasterLayer& lower,
    const RasterLayer& upper,double phase,const SequenceOpticalFlowPolicy&,
    std::size_t& remaining_pixels,std::uint64_t& remaining_comparisons,
    const std::function<bool()>& cancelled);

} // namespace congregation::native

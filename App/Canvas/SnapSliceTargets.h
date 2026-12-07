#pragma once

#include "LayerSlicePlan.h"
#include "SnapLayerTargets.h"
#include <span>

namespace congregation::native {
// A borrowed document and moving-layer set remain immutable until return.
// The caller owns the shared frame, pixel, slice and partition work limits.
struct SnapSliceTargetRequest final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> excluded_layer_ids;
    LayerSliceBudgets budget;
};

// Resolve both explicit and automatically derived edges into detached document
// coordinates. Excluded moving layers cannot snap back to their own slices;
// the automatic partition is recomputed without them. Invalid geometry or a
// depleted work allowance returns no partial targets or document mutation.
[[nodiscard]] std::expected<SnapLayerTargets,std::string>
collect_snap_slice_targets(const SnapSliceTargetRequest&);
} // namespace congregation::native

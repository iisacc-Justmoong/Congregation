#pragma once

#include "LayerSlicePlan.h"
#include <cstddef>
#include <expected>
#include <string_view>
#include <vector>

namespace congregation::native {
// A detached clipped screen-space segment. The presenter chooses LVUI colors
// and line widths; automatic identifies the unoccupied canvas partition.
struct SliceOverlayLine final {
    double x1,y1,x2,y2;
    bool automatic;
};

// The caller owns the immutable derived geometry and explicit viewport. X
// scale already includes pixel aspect correction; flipped reflects around the
// viewport center. The request is borrowed only during this synchronous call.
struct SliceOverlayRequest final {
    const DerivedLayerSlices& slices;
    double x,y,width,height,scale_x,scale_y;
    bool flipped;
    std::size_t maximum_lines;
};

// Convert finite document rectangles to clipped visible edge segments. The
// result owns its memory, does not mutate input or access a GUI, and never
// publishes partial geometry on invalid inputs, overflow or depleted budget.
[[nodiscard]] std::expected<std::vector<SliceOverlayLine>,std::string_view>
make_slice_overlay(const SliceOverlayRequest&);
} // namespace congregation::native

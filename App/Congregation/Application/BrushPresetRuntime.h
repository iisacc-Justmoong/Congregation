#pragma once

#include <Brush/BrushPreset.h>
#include <Brush/BrushState.h>
#include <expected>
#include <string>

namespace congregation::native {
// Produces an independent engine state with the preset's sampled raster tip.
// Existing color, stroke dynamics and material remain owned by the caller's
// current tool. Invalid or non-sampled tips fail without mutating either input.
// The operation is synchronous and has no file, window or document authority.
[[nodiscard]] std::expected<BrushState, std::string>
apply_sampled_brush_tip(const BrushState& current, const BrushPreset& preset);
} // namespace congregation::native

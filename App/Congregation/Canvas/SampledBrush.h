#pragma once

#include <Brush/BrushPreset.h>
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// All source data is borrowed and remains caller-owned. The caller keeps the
// document, exactly one selection mask, base preset and name immutable until
// return, and supplies explicit pixel and dimension limits for this request.
struct SampledBrushRequest final {
    const iiSharedCanvas::Document& document;
    const iiSharedCanvas::RasterMask* dense_selection;
    const iiSharedCanvas::TiledMask* tiled_selection;
    iiSharedCanvas::FrameIndex frame;
    const BrushPreset& base;
    std::string_view name;
    std::uint32_t maximum_dimension;
    std::size_t maximum_samples;
};

// A successful result owns the brush and records its source region; it holds
// no selection, document, file, global catalog, callback or native window.
struct SampledBrush final {
    BrushPreset preset;
    iiSharedCanvas::CanvasRegion region;
};

// Convert an explicitly selected visible composite into a detached grayscale
// brush tip. Invalid frame, name, selection, extent or exhausted work budget
// returns an error without publishing a partial result. The function neither
// writes the document nor accesses files or system resources. Independently
// protected immutable requests may be processed concurrently.
[[nodiscard]] std::expected<SampledBrush, std::string>
capture_sampled_brush(const SampledBrushRequest& request);
} // namespace congregation::native

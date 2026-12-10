#pragma once

#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <string>

namespace congregation::native {
// Half-open world-space occupied content bounds. No source memory is owned or
// retained. An empty but valid layer is represented by any == false.
struct LayerContentBounds final {
    bool any = false;
    double left = 0, top = 0, right = 0, bottom = 0;
};

// Conservatively enclose vector paths and symbolic shape operations in local
// coordinates. Bezier control hulls and stroke radii prevent cropping; exact
// extrema are not required. The shared command budget is consumed explicitly.
[[nodiscard]] std::expected<LayerContentBounds,std::string> vector_content_bounds(
    const iiSharedCanvas::VectorAsset&,std::uint64_t& remaining);

// Include a transformed rectangle only when every resulting coordinate is
// finite and representable by the SDK. The caller serializes access to bounds.
[[nodiscard]] bool include_world_rectangle(LayerContentBounds& bounds,
    const ::AffineTransform& transform, double left, double top, double right, double bottom);

// Validate a non-singular affine before it is used for content placement.
[[nodiscard]] bool valid_layer_affine(const ::AffineTransform& transform) noexcept;

// Measure one supported layer without mutating the document or retaining its
// storage. The caller owns and shares the remaining pixel budget across calls.
// Unsupported content, invalid transforms and exhausted budgets return an
// error. Allocation failures propagate to the caller; no external resources
// are accessed.
[[nodiscard]] std::expected<LayerContentBounds, std::string> measure_layer_content(
    const iiSharedCanvas::Document& document, const iiSharedCanvas::Layer& layer,
    iiSharedCanvas::FrameIndex frame, std::uint64_t& remaining);

// Measure the occupied content of one bitmap or supported vector at the
// explicit frame, including sampled motion. Before the first keyframe the
// result is empty; a missing authored asset or unsupported appearance fails.
// The caller owns the document and shared pixel budget and must keep them
// unchanged by other threads until this synchronous call returns.
[[nodiscard]] std::expected<LayerContentBounds, std::string> measure_snap_layer_content(
    const iiSharedCanvas::Document& document, const iiSharedCanvas::Layer& layer,
    iiSharedCanvas::FrameIndex frame, std::uint64_t& remaining);
} // namespace congregation::native

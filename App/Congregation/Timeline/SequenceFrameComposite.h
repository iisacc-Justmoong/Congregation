#pragma once
#include "SequenceFrameDecode.h"
#include "SequenceOpticalFlow.h"
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>

namespace congregation::native {
// The project owner decides how its ordered tracks map to front/back. A
// renderer must never infer this from platform, display or source filenames.
enum class SequenceTrackOrder { first_is_bottom,first_is_top };
// TimelineCrop stores unitless values. The document owner explicitly chooses
// source pixels or percentages rather than an ambient format assumption.
enum class SequenceCropUnits { pixels,percent };
// Skew is interpreted explicitly as shear factors or angles in degrees.
enum class SequenceSkewUnits { factor,degrees };
// The owner supplies the matched plan, equally ordered decoded rasters and a
// finite output budget. Sources are borrowed synchronously and remain immutable.
struct SequenceCompositeRequest final {
    const SequenceFramePlan& plan;
    std::span<const std::shared_ptr<const RasterLayer>> decoded;
    SequenceTrackOrder track_order;
    SequenceCropUnits crop_units;
    SequenceSkewUnits skew_units;
    std::size_t maximum_output_pixels=0,maximum_composition_pixels=0,maximum_nodes=0;
    std::function<bool()> cancelled;
    std::span<const SequenceCaptionBitmap> caption_bitmaps;
    // Absent leaves optical-flow inputs unavailable; callers opt in with an
    // explicit matcher policy and aggregate comparison budget.
    std::optional<SequenceOpticalFlowPolicy> optical_flow;
};

// Compose a supported frame using the shared canvas engine. The current path
// accepts nested, positioned, anchored, scaled and rotated video clips on
// distinct tracks with normal, multiply, screen or overlay track blending.
// Linear frame blends, nested cross-dissolves and supported clip/track effects
// are evaluated without changing authored data. Effect ranges and track time
// maps use exact frame times; Gaussian sigma supports scalar Hold, Linear and
// monotone Bezier automation. A track effect is applied to its isolated,
// transformed track before track opacity and blending. Optical flow uses the
// explicitly supplied bounded reference matcher. Connected or otherwise
// unsupported effects return an error instead of discarding edits. Active
// captions at each level require matching caller-supplied immutable bitmaps;
// the child is painted before its parent's clip processing. The result is
// detached and no document, history, file or global state is changed.
[[nodiscard]] std::expected<RasterLayer,std::string>
composite_sequence_frame(const SequenceCompositeRequest&);
} // namespace congregation::native

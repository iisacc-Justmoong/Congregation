#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace congregation::native {
// A detached caption selected from one sequence. Its text and style remain
// immutable; the caller owns the returned snapshot and controls its lifetime.
struct SequenceFrameCaption final {
    std::string track_id;
    iiSharedCanvas::TimelineSubtitleClip clip;
    double track_opacity=1;
    // Empty is the root sequence for legacy caller-provided snapshots.
    std::string sequence_id;
};
// A prepared, transparent caption image in sequence-pixel coordinates. The
// caller owns its immutable pixels; no font or native UI object crosses threads.
struct SequenceCaptionBitmap final {
    std::string track_id,clip_id;
    std::int32_t x=0,y=0;
    std::shared_ptr<const ::RasterLayer> pixels;
    // Empty preserves the original root-sequence bitmap contract.
    std::string sequence_id;
};
// Select every enabled caption intersecting the inclusive frame interval.
// Frame times are compared as exact integer rationals and clip ranges are
// half-open. Results follow sequence track order and retain clip order within
// each track. The bounded scan borrows its input synchronously and changes no
// document, filesystem, native font, or global state.
[[nodiscard]] std::expected<std::vector<SequenceFrameCaption>,std::string>
select_sequence_frame_captions(const iiSharedCanvas::TimelineSequence&,std::uint64_t first_frame,
                               std::uint64_t last_frame,std::size_t maximum_items);
} // namespace congregation::native

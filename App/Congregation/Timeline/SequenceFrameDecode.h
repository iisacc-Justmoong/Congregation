#pragma once
#include "SequenceFramePlan.h"
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace congregation::native {
// The external owner supplies all media and finite budgets. The result follows
// the plan's source order; repeated requests for the same source frame share an
// immutable raster. The plan must remain valid only until the call returns.
struct SequenceDecodeRequest final {
    const SequenceFramePlan& plan;
    std::size_t maximum_input_bytes=0,maximum_frame_pixels=0,maximum_total_pixels=0;
    std::size_t maximum_video_frames=0,maximum_video_decoded_bytes=0,maximum_video_packets=0;
    std::function<bool()> cancelled;
};

// Decode documented raw ARGB sequences, still images and supported video in memory. Color
// profiles are normalized to sRGB before publishing pixels. Unsupported or
// animated formats, malformed data and exhausted budgets return no partial
// result; no files, network, global state or document content are changed.
[[nodiscard]] std::expected<std::vector<std::shared_ptr<const RasterLayer>>,std::string>
decode_sequence_frames(const SequenceDecodeRequest&);
} // namespace congregation::native

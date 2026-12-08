#pragma once
#include <Timeline/SequenceFrameComposite.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace congregation::native {
// Detached window policy, read and supplied by its owner. No field discovers a
// resource or device; changing it cannot mutate the document or its media.
struct SequenceRenderPolicy final {
    SequenceTrackOrder track_order;
    SequenceCropUnits crop_units;
    SequenceSkewUnits skew_units;
    std::size_t maximum_items,maximum_matches,maximum_media_bytes,maximum_input_bytes,
        maximum_frame_pixels,maximum_total_pixels,maximum_output_pixels,maximum_video_frames,
        maximum_video_decoded_bytes,maximum_video_packets,maximum_render_batch_frames;
    std::uint64_t maximum_cached_bytes;
    std::uint32_t default_video_transition_frames,default_audio_transition_milliseconds;
    std::size_t maximum_audio_frames,maximum_audio_decoded_bytes,maximum_audio_mix_values,
        maximum_audio_work,maximum_audio_packets;
    std::uint32_t audio_playback_buffer_frames,audio_playback_queued_frames;
    std::optional<SequenceOpticalFlowPolicy> optical_flow;
};
// Parse only borrowed JSON bytes and return an owned, fully validated policy.
// Calls have no external effects and can run concurrently on immutable input.
[[nodiscard]] std::expected<SequenceRenderPolicy,std::string_view>
parse_sequence_render_policy(std::string_view);
} // namespace congregation::native

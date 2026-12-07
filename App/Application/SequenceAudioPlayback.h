#pragma once
#include "SequenceAudioRender.h"
#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace congregation::native {
// A caller grants one synchronous playback worker access to one explicit
// output endpoint (empty means the OS default). The sample owner remains alive
// until return; no document or window state is directly accessible here.
struct SequenceAudioPlaybackRequest final {
    const SequenceAudio& audio;
    std::size_t first_frame=0;
    std::string_view device_id;
    std::uint32_t buffer_frames=0,queued_frames=0;
    std::function<bool()> cancelled;
    // Called once after the first buffer is accepted. A false result prevents
    // further output when the window cannot synchronize its timeline.
    std::function<bool()> started;
};
// This call performs device I/O and must run on a caller-owned worker only
// after an explicit Play request. Cancellation closes the endpoint and drops
// queued audio. Errors include device loss, rejected formats and callback
// failure; this function never mutates application or document state.
[[nodiscard]] std::expected<void,std::string>
play_sequence_audio(const SequenceAudioPlaybackRequest&);
} // namespace congregation::native

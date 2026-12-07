#pragma once
#include "SequenceRenderPolicy.h"
#include <expected>
#include <functional>
#include <string>
#include <vector>

namespace congregation::native {
// The owner supplies a detached document snapshot and an explicit work area.
// PCM is an independently owned, interleaved float result, with no device,
// filesystem, application-global state, or document mutation authority.
struct SequenceAudio final {
    iiSharedCanvas::TimelineTickRange range;
    std::uint32_t sample_rate=0,channels=0;
    std::vector<float> samples;
};
struct SequenceAudioRequest final {
    const iiSharedCanvas::Document& document;
    std::string sequence_id;
    iiSharedCanvas::TimelineTickRange range;
    SequenceRenderPolicy policy;
    std::function<bool()> cancelled;
};
// Synchronously decode owned media and mix the work area, including bounded
// nested audio sequences resampled from each child's own sample grid. Every
// level shares the request's work and decoded-media budgets. All inputs remain
// borrowed for the call. Unsupported sources, effects, exhausted budgets or
// cancellation return no partial output. The caller controls concurrency and
// guards later publication.
[[nodiscard]] std::expected<SequenceAudio,std::string>
render_sequence_audio(const SequenceAudioRequest&);
} // namespace congregation::native

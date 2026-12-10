#pragma once
#include <iiSharedCanvas>
#include "SequenceEffectTime.h"
#include "SequenceFrameCaptions.h"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// One track's dissolve contribution. Phase is shared by both endpoints;
// `incoming` identifies the second endpoint and an absent endpoint is clear.
struct SequenceFrameTransition final {
    std::string id;
    double phase=0;
    bool incoming=false;
    friend bool operator==(const SequenceFrameTransition&,const SequenceFrameTransition&)=default;
};
// One stage of an exact nested clip path. Each stage owns its track and clip
// snapshot, its transition contribution and, when applicable, the sampling
// branch of the child frame. No stage borrows from the document.
struct SequenceFrameStage final {
    std::string sequence_id,track_id;
    iiSharedCanvas::TimelineTrackProperties track;
    iiSharedCanvas::TimelineVideoClip clip;
    std::vector<iiSharedCanvas::TimelineTransition> transitions;
    std::optional<SequenceFrameTransition> transition;
    std::optional<iiSharedCanvas::TimelineFrameInterpolation> child_interpolation;
    // Present on planner-created paths; legacy hand-built static plans may omit it.
    std::optional<SequenceEffectTimes> effect_times;
};
// Media remains immutable and shared with the caller's document. The returned
// shared owner keeps bytes alive; it conveys no filesystem or mutation rights.
struct SequenceFrameSource final {
    iiSharedCanvas::TimelineSourceFrameMatch match;
    std::string owned_media_id,media_type;
    std::shared_ptr<const std::vector<std::uint8_t>> bytes;
    iiSharedCanvas::TimelineVideoStream stream;
    std::vector<SequenceFrameStage> path;
    std::optional<SequenceFrameTransition> transition;
};
// Each sequence's extent and ordered tracks are copied once so nested frames
// can be composited without retaining or re-reading the source project.
struct SequenceFrameSequence final {
    std::string id;
    iiSharedCanvas::TimelineExtent extent;
    std::vector<std::string> track_order;
};
// A nested sequence output exists even when it has no media sources. Its path
// identifies the exact parent clip and interpolation branch; captions belong
// to this child frame and must be composited before its parent clip effects.
struct SequenceFrameVisit final {
    std::string sequence_id;
    std::uint64_t frame=0;
    std::vector<SequenceFrameStage> path;
    std::vector<SequenceFrameCaption> captions;
};
struct SequenceFramePlan final {
    std::string sequence_id;
    std::uint64_t frame=0;
    iiSharedCanvas::TimelineExtent extent;
    std::vector<SequenceFrameSequence> sequences;
    std::vector<SequenceFrameSource> sources;
    std::vector<SequenceFrameCaption> captions;
    std::vector<SequenceFrameVisit> nested_frames;
};
struct SequenceFrameRequest final {
    const iiSharedCanvas::Document& document;
    std::string sequence_id;
    std::uint64_t frame=0;
    std::size_t maximum_items=0,maximum_matches=0;
    std::uint64_t maximum_media_bytes=0;
};

// Resolve exact frame matches, nested source paths and immutable owned media.
// No decoder, rendering, file I/O or publication occurs. Invalid paths and
// budgets fail as a whole. The document is borrowed during this synchronous
// call and the caller serializes its mutation with planning.
[[nodiscard]] std::expected<SequenceFramePlan,std::string>
plan_sequence_frame(const SequenceFrameRequest&);
} // namespace congregation::native

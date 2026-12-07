#pragma once
#include <iiSharedCanvas>
#include "SequenceFrameCaptions.h"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// One stage of an exact nested clip path. All values are detached snapshots;
// the renderer must honor track, clip, effect and transition semantics.
struct SequenceFrameStage final {
    std::string sequence_id,track_id;
    iiSharedCanvas::TimelineTrackProperties track;
    iiSharedCanvas::TimelineVideoClip clip;
    std::vector<iiSharedCanvas::TimelineTransition> transitions;
};
// A root-track dissolve contribution. Phase is shared by both endpoints;
// `incoming` identifies the second endpoint and an absent endpoint is clear.
struct SequenceFrameTransition final {
    std::string id;
    double phase=0;
    bool incoming=false;
    friend bool operator==(const SequenceFrameTransition&,const SequenceFrameTransition&)=default;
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
struct SequenceFramePlan final {
    std::string sequence_id;
    std::uint64_t frame=0;
    iiSharedCanvas::TimelineExtent extent;
    std::vector<SequenceFrameSequence> sequences;
    std::vector<SequenceFrameSource> sources;
    std::vector<SequenceFrameCaption> captions;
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

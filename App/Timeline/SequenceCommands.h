#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// The timeline owner supplies identities, time, selection and work authority.
// These operations edit the independent sequence project, never canvas layers.
enum class SequenceCommand {
    split,extend_start,extend_end,close_gap,lift,extract,make_subsequence
};
struct SequenceCommandRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    SequenceCommand command;
    std::vector<std::string> clip_ids,track_ids;
    std::vector<iiSharedCanvas::TimelineSplitTarget> split_targets;
    std::vector<iiSharedCanvas::TimelineSplitLink> split_links;
    std::int64_t playhead_ticks=0;
    iiSharedCanvas::TimelineTickRange range;
    std::string new_sequence_id,id_prefix;
    std::size_t maximum_items=0;
};

// A synchronous detached plan. The caller retains input until return and owns
// validation against the document revision and all subsequent publication.
// Failure returns no partial project, performs no I/O and changes no history.
// Concurrent requests are safe when their borrowed inputs are not mutated.
[[nodiscard]] std::expected<iiSharedCanvas::TimelineProject,std::string>
plan_sequence_command(const SequenceCommandRequest&);

// The caller chooses the edit scope and owns the complete input snapshot. For
// a selection, only cuts with both adjacent clips selected are considered. A
// media-specific action uses selected clip edges, or the nearest targeted cut
// within one display frame when there is no selection. Durations are explicit
// policy values, independent of machine locale or application preferences.
enum class SequenceDefaultTransitionScope { video, audio, selection };
struct SequenceDefaultTransitionRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id,id_prefix;
    std::span<const std::string> selected_clip_ids,target_track_ids;
    std::int64_t playhead_ticks=0;
    SequenceDefaultTransitionScope scope=SequenceDefaultTransitionScope::selection;
    std::uint32_t video_frames=0,audio_milliseconds=0;
    std::size_t maximum_items=0;
};
// Builds a detached, validated project or returns an error without publication.
// Both source-handle checks and all placements must succeed atomically. The
// caller serializes access to borrowed input and guards publication by revision.
[[nodiscard]] std::expected<iiSharedCanvas::TimelineProject,std::string>
plan_default_sequence_transitions(const SequenceDefaultTransitionRequest&);

// Explicitly namespace the right-hand clips and linked groups produced by a
// split. IDs are deterministic and checked against the borrowed sequence;
// incomplete linked groups or a cut outside a selected clip are rejected.
struct SequenceSplitRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id,id_prefix;
    std::span<const std::string> clip_ids;
    std::int64_t cut_ticks=0;
    std::size_t maximum_items=0;
};
struct SequenceSplitIdentities final {
    std::vector<iiSharedCanvas::TimelineSplitTarget> clips;
    std::vector<iiSharedCanvas::TimelineSplitLink> links;
};
[[nodiscard]] std::expected<SequenceSplitIdentities,std::string>
prepare_sequence_split(const SequenceSplitRequest&);

// Window-owned clip-selection projection. The result has stable sequence
// order and includes all members of a link group only when requested. An
// unknown clip, duplicate identity or exceeded budget rejects the update.
struct SequenceSelectionRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> current;
    std::span<const std::string> requested;
    bool additive=false,linked=false;
    std::size_t maximum_items=0;
};
class SequenceSelectionPlanner final {
public:
    [[nodiscard]] std::expected<std::vector<std::string>,std::string>
    execute(const SequenceSelectionRequest&) const;
};

// Select clips under a half-open playhead position on explicit target tracks.
// Track and clip values remain borrowed; the result owns only their identities.
struct SequencePlayheadSelectionRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> track_ids;
    std::int64_t playhead_ticks=0;
    bool linked=false;
    std::size_t maximum_items=0;
};
class SequencePlayheadSelection final {
public:
    [[nodiscard]] std::expected<std::vector<std::string>,std::string>
    execute(const SequencePlayheadSelectionRequest&) const;
};

// A read-only projection for a timeline view or an independent agent. Tick
// values retain exact edit coordinates; frame values are display geometry only.
struct SequenceClipProjection final {
    std::string id,name,link_group_id;
    std::int64_t start_ticks=0,duration_ticks=0;
    double first_frame=0,end_frame=0;
    bool enabled=false,selected=false,through_before=false,through_after=false;
    // Display text is detached from the authored clip name; subtitle rows can
    // show their text without changing metadata or merge compatibility.
    std::string display_label;
};
// Transition intervals are passive, owned view data; editing still requires
// an explicit sequence command and the current document revision.
struct SequenceTransitionProjection final {
    std::string id,name,type_id,from_clip_id,to_clip_id;
    std::int64_t start_ticks=0,duration_ticks=0;
    double first_frame=0,end_frame=0;
    bool enabled=false;
};
struct SequenceTrackProjection final {
    std::string id,name;
    iiSharedCanvas::TimelineStreamKind kind;
    bool enabled=false,locked=false,muted=false;
    std::vector<SequenceClipProjection> clips;
    std::vector<SequenceTransitionProjection> transitions;
};
struct SequenceProjection final {
    std::string id,name;
    iiSharedCanvas::TimelineTimeBase time_base;
    iiSharedCanvas::TimelineFrameRate frame_rate;
    std::int64_t start_ticks=0,duration_ticks=0;
    std::optional<iiSharedCanvas::TimelineTickRange> work_area;
    std::vector<SequenceTrackProjection> tracks;
};
struct SequenceProjectionRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> selected_clip_ids;
    bool show_through_edits=false;
    std::size_t maximum_items=0;
};
// The returned projection owns all strings and arrays, and cannot mutate the
// model. Callers serialize the source and publish or discard the whole result.
[[nodiscard]] std::expected<SequenceProjection,std::string>
project_sequence(const SequenceProjectionRequest&);

// Map an integer display-frame boundary to sequence ticks, rounding a
// fractional tick to the nearest tick (half upward). Arithmetic is exact and
// checked even when the time base cannot represent every video frame exactly.
[[nodiscard]] std::expected<std::int64_t,std::string_view>
sequence_frame_to_ticks(const SequenceProjection&,std::uint64_t frame) noexcept;

// Find the common empty interval containing the playhead on every explicit
// target track. An empty optional means there is no common gap at that point.
// Input remains borrowed and the bounded result owns no project references.
struct SequenceGapRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::vector<std::string> track_ids;
    std::int64_t playhead_ticks=0;
    std::size_t maximum_items=0;
};
[[nodiscard]] std::expected<std::optional<iiSharedCanvas::TimelineTickRange>,std::string>
sequence_gap_at_playhead(const SequenceGapRequest&);

// Navigate the actual project timeline, rather than the canvas-layer
// timeline. Sequence scope combines occupancy across all tracks; track scope
// searches the explicit target tracks independently. The result is an owned
// frame index inside the nearest gap, or an empty value when none is visible.
struct SequenceGapNavigationRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::vector<std::string> track_ids;
    std::uint64_t frame=0;
    bool all_tracks=false,previous=false;
    std::size_t maximum_items=0;
};
[[nodiscard]] std::expected<std::optional<int>,std::string>
navigate_sequence_gap(const SequenceGapNavigationRequest&);

// Insert one generated caption at a caller-supplied playhead. Its positive
// duration is limited by the sequence end and the next caption on the same
// track; existing clips are never overwritten. The caller supplies the text,
// duration, identity and work budget, then publishes against the same revision.
struct SequenceCaptionInsertRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id,track_id,clip_id,text;
    std::int64_t playhead_ticks=0;
    std::uint32_t duration_milliseconds=0;
    std::size_t maximum_items=0;
};
struct SequenceCaptionInsertPlan final {
    iiSharedCanvas::TimelineProject project;
    std::string clip_id;
    std::int64_t start_ticks=0,duration_ticks=0;
};
[[nodiscard]] std::expected<SequenceCaptionInsertPlan,std::string>
plan_sequence_caption_insert(const SequenceCaptionInsertRequest&);

// Split the single caption crossing the playhead on one unlocked track. The
// text and style are retained on both clips, as in the timeline operation.
// Overlapping candidates and incomplete linked groups are rejected. The caller
// supplies the ID prefix and owns revision-checked publication of the result.
struct SequenceCaptionSplitRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id,track_id,id_prefix;
    std::int64_t playhead_ticks=0;
    std::size_t maximum_items=0;
};
struct SequenceCaptionSplitPlan final {
    iiSharedCanvas::TimelineProject project;
    std::string left_clip_id,right_clip_id;
};
[[nodiscard]] std::expected<SequenceCaptionSplitPlan,std::string>
plan_sequence_caption_split(const SequenceCaptionSplitRequest&);

// Merge selected, compatible plain-text caption segments on one track. The
// caller supplies both an item and resulting-text budget, serializes access,
// and publishes the owned candidate against the same document revision.
// Unsupported styling, external sources, links or transitions fail closed.
struct SequenceCaptionMergeRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> clip_ids;
    std::size_t maximum_items=0,maximum_text_bytes=0;
};
struct SequenceCaptionMergePlan final {
    iiSharedCanvas::TimelineProject project;
    std::string clip_id;
};
[[nodiscard]] std::expected<SequenceCaptionMergePlan,std::string>
plan_sequence_caption_merge(const SequenceCaptionMergeRequest&);

// Find the first displayable frame of the closest enabled caption segment in
// the requested direction. The current segment is skipped when navigating
// backward. Each candidate consumes up to 32 work units for exact frame search;
// the read-only operation owns no borrowed data or state.
struct SequenceCaptionNavigationRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::uint64_t frame=0;
    bool previous=false;
    std::size_t maximum_items=0;
};
[[nodiscard]] std::expected<std::optional<int>,std::string>
navigate_sequence_caption(const SequenceCaptionNavigationRequest&);
} // namespace congregation::native

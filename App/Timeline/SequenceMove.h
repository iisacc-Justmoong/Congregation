#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace congregation::native {

// A detached snap projection. The project and exclusion IDs are borrowed only
// during the call; the returned sorted frame coordinates own their storage.
// The caller supplies the complete work limit and serializes project access.
struct SequenceSnapTargetRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> excluded_clip_ids;
    std::optional<std::uint64_t> playhead_frame;
    std::size_t maximum_items=0;
};
[[nodiscard]] std::expected<std::vector<double>,std::string>
project_sequence_snap_targets(const SequenceSnapTargetRequest&);

// One drag of an explicit selection. The requested delta is in edit frames,
// while tolerance is measured in the caller's view pixels. Optional source
// and destination tracks move selected clips of the source's stream kind by
// the same track offset; linked clips of other kinds retain their own tracks.
// The caller owns selection and the document revision; no window, filesystem,
// or project state is retained or changed by planning.
struct SequenceClipMoveRequest final {
    const iiSharedCanvas::TimelineProject& project;
    std::string sequence_id;
    std::span<const std::string> clip_ids;
    double delta_frames=0,pixels_per_frame=0,tolerance_pixels=0;
    std::uint64_t playhead_frame=0;
    bool snap_enabled=false;
    std::size_t maximum_items=0;
    std::string source_track_id,destination_track_id;
    // Explicitly grant replacement of occupied destination intervals. The
    // conservative default keeps existing non-interactive callers compatible.
    bool overwrite=false;
};
struct SequenceClipMovePlan final {
    std::int64_t delta_ticks=0;
    double delta_frames=0;
    std::optional<double> snapped_frame;
    // Each pair identifies a changed source track and its destination. The
    // returned strings are owned independently of the borrowed project.
    std::vector<std::pair<std::string,std::string>> track_destinations;
};

// Resolve both edges of every selected clip against nonselected clip edges,
// markers, sequence boundaries and the playhead. A vertical move can snap back
// to its original time. Track locks, incompatible destinations and transition
// ownership reject the entire move. Collisions require explicit overwrite
// authority. A zero time and track delta is a valid no-op.
[[nodiscard]] std::expected<SequenceClipMovePlan,std::string>
plan_sequence_clip_move(const SequenceClipMoveRequest&);

struct SequenceClipMoveResult final {
    iiSharedCanvas::TimelineProject project;
    SequenceClipMovePlan plan;
};
// Replans and constructs one validated project value. Clip-local content and
// effects retain their domains; transitions wholly owned by the selection move
// with it. The owner publishes the value against the revision it borrowed.
[[nodiscard]] std::expected<SequenceClipMoveResult,std::string>
move_sequence_clips(const SequenceClipMoveRequest&);
} // namespace congregation::native

#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {

// Sequence scope finds an interval empty across all tracks; track scope finds
// the nearest empty interval on any explicitly supplied target track.
enum class TimelineGapScope { sequence, tracks };
enum class TimelineGapDirection { previous, next };

// The owner retains document and identity storage throughout the synchronous
// query and serializes access to them. A successful empty result means no
// matching gap, while an error leaves all caller-owned data unchanged.
struct TimelineGapQuery final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> track_ids;
    iiSharedCanvas::FrameIndex position;
    TimelineGapScope scope;
    TimelineGapDirection direction;
    std::size_t maximum_work_items;
};

// Orchestrates bounded projection and the SDK gap index without taking
// ownership or accessing windows, files, clocks, globals, or shared state.
[[nodiscard]] std::expected<std::optional<iiSharedCanvas::FrameIndex>, std::string>
find_timeline_gap(const TimelineGapQuery& query);

// Convert a gap frame for a caller-owned playhead only when the view can
// represent it. This does not access or modify a document or timeline.
[[nodiscard]] std::expected<double, std::string_view>
timeline_gap_seek_time(iiSharedCanvas::FrameIndex frame, double rate, double duration) noexcept;

// Stateless single-entry adapter for callers that need an execution object.
// Separate calls are safe concurrently when borrowed inputs are not mutated.
class TimelineGapNavigator final {
public:
    [[nodiscard]] std::expected<std::optional<iiSharedCanvas::FrameIndex>, std::string>
    execute(const TimelineGapQuery& query) const;
};

} // namespace congregation::native

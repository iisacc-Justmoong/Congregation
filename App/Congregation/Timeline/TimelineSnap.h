#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace congregation::native {
// Project document timing into a bounded owned list. No input is retained and
// a failed projection returns no partial targets or document mutations.
[[nodiscard]] std::expected<std::vector<double>,std::string_view>
project_timeline_snap_targets(const iiSharedCanvas::Document& document,std::size_t maximum_entries);

// The caller owns both the document and the detached returned boundaries;
// this operation retains no views and does not mutate document or history.
class TimelineSnapTargets final {
public:
    [[nodiscard]] std::expected<std::vector<double>,std::string_view>
    execute(const iiSharedCanvas::Document& document,std::size_t maximum_entries) const;
};

// The owner supplies sorted detached targets and keeps them alive through
// use of the returned prefix. The query never mutates either input.
[[nodiscard]] std::span<const double> timeline_snap_targets_within(
    std::span<const double> targets, double maximum_frame) noexcept;

// All coordinates and authority are caller supplied. The borrowed target span
// must remain valid through the synchronous call; one comparison is charged
// for each target examined by the underlying screen-space solver.
struct TimelineSnapQuery final {
    bool enabled;
    double position, pixels_per_frame, tolerance_pixels;
    std::span<const double> targets;
    std::size_t maximum_comparisons;
};
struct TimelineSnapResult final { double position; bool matched; };

// Resolve one borrowed request synchronously, with no external resource access.
[[nodiscard]] std::expected<TimelineSnapResult,std::string_view>
resolve_timeline_snap(const TimelineSnapQuery& query) noexcept;

// Stateless single-axis adapter; callers own position, lifetime and ordering.
class TimelineSnapPlanner final {
public:
    [[nodiscard]] std::expected<TimelineSnapResult,std::string_view>
    execute(const TimelineSnapQuery& query) const noexcept;
};
} // namespace congregation::native

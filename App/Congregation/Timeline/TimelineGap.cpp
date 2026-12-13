#include "TimelineGap.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace congregation::native {

std::expected<double, std::string_view>
timeline_gap_seek_time(iiSharedCanvas::FrameIndex frame, double rate, double duration) noexcept {
    if (!std::isfinite(rate) || rate <= 0 || !std::isfinite(duration) || duration <= 0)
        return std::unexpected("The timeline view timing is invalid");
    // TimelineModel stores its playhead as an int. Check before converting or
    // rounding so a document's wider FrameIndex cannot overflow that owner.
    if (std::uint64_t(frame) > std::uint64_t(std::numeric_limits<int>::max()))
        return std::unexpected("The gap is outside the timeline view's frame range");
    const auto seconds = double(frame) / rate;
    if (!std::isfinite(seconds) || seconds > duration)
        return std::unexpected("The gap is outside the timeline view's duration");
    // Refuse a target if floating-point conversion cannot round-trip it to the
    // frame that the owner will actually display.
    const auto round_trip = seconds * rate;
    if (!std::isfinite(round_trip) || std::llround(round_trip) != frame)
        return std::unexpected("The gap cannot be represented by the timeline view");
    return seconds;
}

// This free orchestration function borrows the document only during its call.
// It projects the same authored ranges shown by TimelineView into detached
// SDK tracks and asks the SDK for gaps; it owns no window or mutable document.
std::expected<std::optional<iiSharedCanvas::FrameIndex>, std::string>
find_timeline_gap(const TimelineGapQuery& query) {
    using namespace iiSharedCanvas;
    const auto count = query.document.timeline.frameCount;
    if (!count || query.position > count)
        return std::unexpected("The playhead is outside a nonempty timeline");
    if (query.scope != TimelineGapScope::sequence && query.scope != TimelineGapScope::tracks)
        return std::unexpected("Unknown timeline gap scope");
    if (query.direction != TimelineGapDirection::previous && query.direction != TimelineGapDirection::next)
        return std::unexpected("Unknown timeline gap direction");

    try {
        auto remaining = query.maximum_work_items;
        const auto charge = [&](std::size_t amount) {
            if (amount > remaining) return false;
            remaining -= amount;
            return true;
        };
        const auto visual_count = query.document.layers.size();
        const auto audio_count = query.document.audioTracks.size();
        if (visual_count > std::numeric_limits<std::size_t>::max() - audio_count ||
            !charge(visual_count + audio_count) || !charge(query.track_ids.size()))
            return std::unexpected("Timeline gap work budget exceeded");

        // Detect ambiguous identities even when a particular track is not a
        // target. Views into these strings never escape the borrowed document.
        std::unordered_set<std::string_view> known;
        known.reserve(visual_count + audio_count);
        for (const auto& layer : query.document.layers) {
            const auto& id = layerProperties(layer).id;
            if (id.empty() || !known.emplace(id).second)
                return std::unexpected("Timeline track identity is missing or duplicated");
        }
        for (const auto& track : query.document.audioTracks) {
            if (track.id.empty() || !known.emplace(track.id).second)
                return std::unexpected("Timeline track identity is missing or duplicated");
        }

        std::unordered_set<std::string_view> requested;
        if (query.scope == TimelineGapScope::tracks) {
            if (query.track_ids.empty()) return std::unexpected("Select at least one timeline track");
            requested.reserve(query.track_ids.size());
            for (const auto& id : query.track_ids)
                if (!known.contains(id) || !requested.emplace(id).second)
                    return std::unexpected("Timeline track identity is unknown or duplicated");
        }

        const auto number_of_tracks = query.scope == TimelineGapScope::sequence ? std::size_t{1} : requested.size();
        // TimelineGapIndex checks track identities against the complete input.
        // Charge its quadratic upper bound before creating any projected data.
        if (number_of_tracks && (number_of_tracks > remaining / number_of_tracks ||
                                 !charge(number_of_tracks * number_of_tracks)))
            return std::unexpected("Timeline gap work budget exceeded");

        TimelineSequence projected;
        projected.startTicks = 0;
        projected.durationTicks = count;
        std::vector<std::string> index_ids;
        if (query.scope == TimelineGapScope::sequence) {
            TimelineVideoTrack combined;
            combined.properties.id = "document-timeline";
            index_ids.push_back(combined.properties.id);
            projected.tracks.emplace_back(std::move(combined));
        }
        const auto included = [&](std::string_view id) {
            return query.scope == TimelineGapScope::sequence || requested.contains(id);
        };
        const auto add_track = [&](std::string_view id) -> TimelineVideoTrack& {
            if (query.scope == TimelineGapScope::sequence)
                return std::get<TimelineVideoTrack>(projected.tracks.front());
            TimelineVideoTrack track;
            track.properties.id = std::string(id);
            index_ids.push_back(track.properties.id);
            projected.tracks.emplace_back(std::move(track));
            return std::get<TimelineVideoTrack>(projected.tracks.back());
        };
        const auto add_clip = [&](TimelineVideoTrack& track, std::uint64_t first, std::uint64_t duration) {
            if (!duration || first >= count || duration > std::uint64_t(count) - first || !charge(1))
                return false;
            TimelineVideoClip clip;
            clip.properties.timelineRange = {static_cast<std::int64_t>(first), static_cast<std::int64_t>(duration)};
            track.clips.push_back(std::move(clip));
            return true;
        };

        for (const auto& layer : query.document.layers) {
            const auto& properties = layerProperties(layer);
            if (!included(properties.id)) continue;
            if (properties.frameRange &&
                (properties.frameRange->firstFrame > properties.frameRange->lastFrame ||
                 properties.frameRange->lastFrame >= count))
                return std::unexpected("Invalid visual track exposure");
            auto& track = add_track(properties.id);
            std::optional<LayerFrameRange> range;
            if (std::holds_alternative<VideoLayer>(layer)) {
                const auto first = properties.frameRange ? properties.frameRange->firstFrame : FrameIndex{0};
                if (resolveAssetAt(query.document, layer, first))
                    range = properties.frameRange.value_or(LayerFrameRange{0, count - 1});
            } else if (keyframedLayerSource(layer)) {
                range = properties.frameRange;
            } else {
                range = staticLayerTimelineRange(query.document, layer);
            }
            if (range && !add_clip(track, range->firstFrame,
                                   std::uint64_t(range->lastFrame) - range->firstFrame + 1))
                return std::unexpected("Invalid visual range or timeline gap work budget exceeded");
        }
        for (const auto& source : query.document.audioTracks) {
            if (!included(source.id)) continue;
            auto& track = add_track(source.id);
            for (const auto& clip : source.clips)
                if (!add_clip(track, clip.startFrame, clip.durationFrames))
                    return std::unexpected("Invalid audio range or timeline gap work budget exceeded");
        }

        // The SDK indexes half-open gaps; choose a start strictly in the
        // requested direction without changing playhead, selection, or history.
        const auto gaps = TimelineGapIndex{}(projected, index_ids);
        if (!gaps.ok()) return std::unexpected(gaps.error);
        std::optional<FrameIndex> result;
        for (const auto& gap : gaps.gaps) {
            const auto start = static_cast<FrameIndex>(gap.range.start);
            if (query.direction == TimelineGapDirection::next && start > query.position &&
                (!result || start < *result)) result = start;
            if (query.direction == TimelineGapDirection::previous && start < query.position &&
                (!result || start > *result)) result = start;
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for timeline gap navigation");
    } catch (const std::length_error&) {
        return std::unexpected("Timeline gap work budget exceeded");
    }
}

std::expected<std::optional<iiSharedCanvas::FrameIndex>, std::string>
TimelineGapNavigator::execute(const TimelineGapQuery& query) const {
    return find_timeline_gap(query);
}

} // namespace congregation::native

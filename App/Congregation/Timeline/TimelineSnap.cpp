#include "TimelineSnap.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
// Project bounded, document-owned timing into detached screen-independent
// boundaries. Group visibility and layer visibility do not alter timing. The
// caller serializes access and owns both the document and returned storage.
std::expected<std::vector<double>,std::string_view>
project_timeline_snap_targets(const iiSharedCanvas::Document& document,std::size_t maximum_entries) {
    using namespace iiSharedCanvas;
    if (!document.timeline.frameCount) return std::unexpected("A nonempty timeline is required");
    try {
        std::vector<double> targets;
        const auto append=[&](std::uint64_t frame) {
            if (frame>document.timeline.frameCount || targets.size()>=maximum_entries) return false;
            targets.push_back(static_cast<double>(frame));
            return true;
        };
        if (!append(0) || !append(document.timeline.frameCount))
            return std::unexpected("Timeline snap target budget exceeded");
        for (const auto& frame : document.frames)
            if (!frame.keyframes.empty() && !append(frame.index))
                return std::unexpected("Timeline snap keyframe or budget is invalid");
        for (const auto& layer : document.layers) {
            const auto& properties=layerProperties(layer);
            if (properties.frameRange) {
                const auto& range=*properties.frameRange;
                if (range.firstFrame>range.lastFrame ||
                    !append(range.firstFrame) || !append(std::uint64_t(range.lastFrame)+1))
                    return std::unexpected("Timeline snap layer exposure or budget is invalid");
            }
            for (const auto& key : properties.motion)
                if (!append(key.frame)) return std::unexpected("Timeline snap motion or budget is invalid");
        }
        for (const auto& track : document.audioTracks) for (const auto& clip : track.clips) {
            const auto end=std::uint64_t(clip.startFrame)+clip.durationFrames;
            if (!clip.durationFrames || !append(clip.startFrame) || !append(end))
                return std::unexpected("Timeline snap audio range or budget is invalid");
        }
        std::ranges::sort(targets);
        targets.erase(std::unique(targets.begin(),targets.end()),targets.end());
        return targets;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for timeline snap targets");
    } catch (const std::length_error&) {
        return std::unexpected("Timeline snap target budget exceeded");
    }
}

std::expected<std::vector<double>,std::string_view>
TimelineSnapTargets::execute(const iiSharedCanvas::Document& document,std::size_t maximum_entries) const {
    return project_timeline_snap_targets(document,maximum_entries);
}

std::span<const double> timeline_snap_targets_within(
    std::span<const double> targets, double maximum_frame) noexcept {
    if (targets.empty() || !std::isfinite(maximum_frame) || maximum_frame < 0) return {};
    // Projection returns sorted values; the prefix borrows caller storage and
    // excludes boundaries the owning playhead cannot actually reach.
    const auto end = std::upper_bound(targets.begin(), targets.end(), maximum_frame);
    return targets.first(static_cast<std::size_t>(end - targets.begin()));
}

// Screen-space tolerance remains stable as the caller changes zoom. Earlier
// targets win exact distance ties regardless of input order; no input is kept.
std::expected<TimelineSnapResult,std::string_view>
resolve_timeline_snap(const TimelineSnapQuery& query) noexcept {
    if (!std::isfinite(query.position) || !std::isfinite(query.pixels_per_frame) ||
        query.pixels_per_frame<=0 || !std::isfinite(query.tolerance_pixels) || query.tolerance_pixels<0)
        return std::unexpected("Invalid timeline snap geometry");
    if (!query.enabled) return TimelineSnapResult{query.position,false};
    if (query.targets.size()>query.maximum_comparisons)
        return std::unexpected("Timeline snap comparison budget exceeded");
    TimelineSnapResult result{query.position,false};
    double best=std::numeric_limits<double>::infinity();
    for (const auto target : query.targets) {
        const auto delta=target-query.position;
        if (!std::isfinite(target) || !std::isfinite(delta))
            return std::unexpected("Invalid timeline snap target");
        const auto distance=std::abs(delta)*query.pixels_per_frame;
        if (distance<=query.tolerance_pixels &&
            (!result.matched || distance<best || (distance==best && target<result.position))) {
            result={target,true}; best=distance;
        }
    }
    return result;
}

std::expected<TimelineSnapResult,std::string_view>
TimelineSnapPlanner::execute(const TimelineSnapQuery& query) const noexcept {
    return resolve_timeline_snap(query);
}
} // namespace congregation::native

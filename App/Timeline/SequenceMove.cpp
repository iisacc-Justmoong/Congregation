#include "SequenceMove.h"
#include "SequenceCommands.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
using IdSet=std::unordered_set<std::string_view>;

// The validated project bounds every absolute tick to its sequence. Marker
// positions are local to their owner; content windows retain original clip
// coordinates, so invisible markers are excluded without signed overflow.
std::optional<std::int64_t> visible_clip_marker(const TimelineClipProperties& clip,
                                                const TimelineMarker& marker) noexcept {
    const auto duration=clip.timelineRange.duration;
    const auto offset=clip.contentWindow ? clip.contentWindow->offsetTicks : 0;
    std::int64_t relative=0;
    if (offset>=0) {
        if (marker.range.start<offset) return {};
        relative=marker.range.start-offset;
    } else {
        if (offset < -duration) return {};
        const auto before=-offset;
        if (marker.range.start>duration-before) return {};
        relative=marker.range.start+before;
    }
    if (relative<0 || relative>duration) return {};
    return clip.timelineRange.start+relative;
}

std::expected<std::vector<std::int64_t>,std::string>
snap_ticks(const TimelineSequence& sequence,const IdSet& excluded,
           std::optional<std::int64_t> playhead,std::size_t maximum) {
    std::vector<std::int64_t> result;
    const auto append=[&](std::int64_t value) {
        if (result.size()>=maximum) return false;
        result.push_back(value);return true;
    };
    const auto end=sequence.startTicks+sequence.durationTicks;
    if (!append(sequence.startTicks) || !append(end))
        return std::unexpected("Sequence snap targets exceed the work budget");
    for (const auto& marker:sequence.markers)
        if (!append(sequence.startTicks+marker.range.start))
            return std::unexpected("Sequence snap targets exceed the work budget");
    bool fits=true;
    for (const auto& track:sequence.tracks) std::visit([&](const auto& typed) {
        if (!fits) return;
        for (const auto& marker:typed.properties.markers)
            if (!append(sequence.startTicks+marker.range.start)) {fits=false;return;}
        for (const auto& clip:typed.clips) {
            const auto& value=clip.properties;
            if (excluded.contains(value.id)) continue;
            if (!append(value.timelineRange.start) || !append(value.timelineRange.start+value.timelineRange.duration)) {
                fits=false;return;
            }
            for (const auto& marker:value.markers)
                if (const auto tick=visible_clip_marker(value,marker);tick && !append(*tick)) {fits=false;return;}
        }
        for (const auto& transition:typed.transitions) {
            if (excluded.contains(transition.fromClipId) || excluded.contains(transition.toClipId)) continue;
            if (!append(transition.timelineRange.start) ||
                !append(transition.timelineRange.start+transition.timelineRange.duration)) {fits=false;return;}
        }
    },track);
    if (!fits || (playhead && !append(*playhead)))
        return std::unexpected("Sequence snap targets exceed the work budget");
    std::ranges::sort(result);
    result.erase(std::unique(result.begin(),result.end()),result.end());
    return result;
}

long double frames_per_tick(const TimelineSequence& sequence) noexcept {
    return static_cast<long double>(sequence.timeBase.numerator)*sequence.editingFrameRate.numerator/
        (static_cast<long double>(sequence.timeBase.denominator)*sequence.editingFrameRate.denominator);
}
double frame_of(const TimelineSequence& sequence,std::int64_t tick,long double factor) noexcept {
    return static_cast<double>((static_cast<long double>(tick)-sequence.startTicks)*factor);
}

// Clamp before conversion: on platforms where long double is binary64 the
// largest signed integer itself rounds upward and must never be cast directly.
std::int64_t bounded_tick(long double value,std::int64_t lower,std::int64_t upper) noexcept {
    if (value<=static_cast<long double>(lower)) return lower;
    if (value>=static_cast<long double>(upper)) return upper;
    return static_cast<std::int64_t>(value);
}

bool transition_is_split(const TimelineTransition& transition,const IdSet& ids) noexcept {
    return !transition.fromClipId.empty() && !transition.toClipId.empty() &&
        ids.contains(transition.fromClipId)!=ids.contains(transition.toClipId);
}
bool transition_moves(const TimelineTransition& transition,const IdSet& ids) noexcept {
    return ids.contains(transition.fromClipId) || ids.contains(transition.toClipId);
}

// Compute track destinations without changing the project. Only tracks of the
// dragged stream kind change; other selected kinds retain their tracks while
// sharing the same time delta. The mapping is injective, so distinct source
// tracks cannot merge their selected clips into one destination accidentally.
std::expected<std::vector<std::size_t>,std::string>
track_destinations(const TimelineSequence& sequence,const std::vector<bool>& selected,
                   const std::string& source_id,const std::string& destination_id) {
    std::vector<std::size_t> result(sequence.tracks.size());
    std::iota(result.begin(),result.end(),std::size_t{0});
    if (source_id.empty() && destination_id.empty()) return result;
    if (source_id.empty() || destination_id.empty())
        return std::unexpected("A sequence track move requires both source and destination tracks");
    std::size_t source=sequence.tracks.size(),destination=sequence.tracks.size();
    for (std::size_t i=0;i<sequence.tracks.size();++i) {
        const auto& id=timelineTrackProperties(sequence.tracks[i]).id;
        if (id==source_id) source=i;
        if (id==destination_id) destination=i;
    }
    if (source==sequence.tracks.size() || destination==sequence.tracks.size() || !selected[source])
        return std::unexpected("The sequence move source or destination track is unavailable");
    const auto kind=sequence.tracks[source].index();
    if (sequence.tracks[destination].index()!=kind)
        return std::unexpected("A sequence clip must remain on a compatible track");
    std::vector<std::size_t> compatible;
    for (std::size_t i=0;i<sequence.tracks.size();++i)
        if (sequence.tracks[i].index()==kind) compatible.push_back(i);
    const auto source_rank=std::size_t(std::ranges::find(compatible,source)-compatible.begin());
    const auto destination_rank=std::size_t(std::ranges::find(compatible,destination)-compatible.begin());
    for (std::size_t rank=0;rank<compatible.size();++rank) {
        const auto index=compatible[rank];
        if (!selected[index]) continue;
        if (destination_rank>=source_rank) {
            const auto offset=destination_rank-source_rank;
            if (offset>=compatible.size()-rank)
                return std::unexpected("The selection has no compatible destination track");
            result[index]=compatible[rank+offset];
        } else {
            const auto offset=source_rank-destination_rank;
            if (rank<offset) return std::unexpected("The selection has no compatible destination track");
            result[index]=compatible[rank-offset];
        }
    }
    return result;
}
} // namespace

std::expected<std::vector<double>,std::string>
project_sequence_snap_targets(const SequenceSnapTargetRequest& request) {
    try {
        const auto projection=project_sequence({request.project,request.sequence_id,request.excluded_clip_ids,
                                                false,request.maximum_items});
        if (!projection) return std::unexpected(projection.error());
        const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
        if (!sequence) return std::unexpected("The sequence is unavailable");
        std::optional<std::int64_t> playhead;
        if (request.playhead_frame) {
            const auto tick=sequence_frame_to_ticks(*projection,*request.playhead_frame);
            if (!tick) return std::unexpected(std::string(tick.error()));
            playhead=*tick;
        }
        IdSet excluded;excluded.reserve(request.excluded_clip_ids.size());
        for (const auto& id:request.excluded_clip_ids) excluded.insert(id);
        auto ticks=snap_ticks(*sequence,excluded,playhead,request.maximum_items);
        if (!ticks) return std::unexpected(ticks.error());
        const auto factor=frames_per_tick(*sequence);
        if (!std::isfinite(factor) || factor<=0) return std::unexpected("The sequence timing is invalid");
        std::vector<double> result;result.reserve(ticks->size());
        for (const auto tick:*ticks) {
            const auto frame=frame_of(*sequence,tick,factor);
            if (!std::isfinite(frame)) return std::unexpected("A sequence snap target is not representable");
            result.push_back(frame);
        }
        std::ranges::sort(result);
        result.erase(std::unique(result.begin(),result.end()),result.end());
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for sequence snap targets");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot project sequence snap targets: ")+error.what());
    }
}

std::expected<SequenceClipMovePlan,std::string>
plan_sequence_clip_move(const SequenceClipMoveRequest& request) {
    if (request.clip_ids.empty() || !std::isfinite(request.delta_frames) ||
        !std::isfinite(request.pixels_per_frame) || request.pixels_per_frame<=0 ||
        !std::isfinite(request.tolerance_pixels) || request.tolerance_pixels<0)
        return std::unexpected("Invalid sequence move selection or geometry");
    try {
        const auto projection=project_sequence({request.project,request.sequence_id,request.clip_ids,
                                                false,request.maximum_items});
        if (!projection) return std::unexpected(projection.error());
        const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
        if (!sequence) return std::unexpected("The sequence is unavailable");
        const auto playhead=sequence_frame_to_ticks(*projection,request.playhead_frame);
        if (!playhead) return std::unexpected(std::string(playhead.error()));
        const auto factor=frames_per_tick(*sequence);
        if (!std::isfinite(factor) || factor<=0) return std::unexpected("The sequence timing is invalid");
        IdSet ids;ids.reserve(request.clip_ids.size());
        for (const auto& id:request.clip_ids) ids.insert(id);
        std::vector<std::int64_t> edges;edges.reserve(ids.size()*2);
        const auto sequence_end=sequence->startTicks+sequence->durationTicks;
        std::int64_t lower=-sequence->durationTicks,upper=sequence->durationTicks;
        bool locked=false;
        std::vector<bool> selected_tracks(sequence->tracks.size());
        std::vector<bool> split_transitions(sequence->tracks.size());
        for (std::size_t track_index=0;track_index<sequence->tracks.size();++track_index)
            std::visit([&](const auto& typed) {
            for (const auto& clip:typed.clips) if (ids.contains(clip.properties.id)) {
                const auto range=clip.properties.timelineRange;
                selected_tracks[track_index]=true;
                locked=locked || typed.properties.locked;
                lower=std::max(lower,sequence->startTicks-range.start);
                upper=std::min(upper,sequence_end-(range.start+range.duration));
                edges.push_back(range.start);edges.push_back(range.start+range.duration);
            }
            for (const auto& transition:typed.transitions) {
                split_transitions[track_index]=split_transitions[track_index] || transition_is_split(transition,ids);
                if (transition_moves(transition,ids)) {
                    const auto range=transition.timelineRange;
                    lower=std::max(lower,sequence->startTicks-range.start);
                    upper=std::min(upper,sequence_end-(range.start+range.duration));
                }
            }
        },sequence->tracks[track_index]);
        if (locked || edges.size()!=ids.size()*2)
            return std::unexpected("A selected sequence clip is unavailable or on a locked track");
        const auto destinations=track_destinations(*sequence,selected_tracks,request.source_track_id,
                                                   request.destination_track_id);
        if (!destinations) return std::unexpected(destinations.error());
        std::vector<std::pair<std::string,std::string>> changed_tracks;
        for (std::size_t i=0;i<destinations->size();++i) if (selected_tracks[i]) {
            const auto& target=timelineTrackProperties(sequence->tracks[(*destinations)[i]]);
            if (target.locked) return std::unexpected("A destination sequence track is locked");
            if ((*destinations)[i]!=i)
                changed_tracks.emplace_back(timelineTrackProperties(sequence->tracks[i]).id,target.id);
        }
        const auto desired=std::clamp(static_cast<long double>(request.delta_frames),
                                      static_cast<long double>(lower)*factor,static_cast<long double>(upper)*factor);
        const auto whole_frames=std::round(desired);
        auto delta=bounded_tick(std::round(whole_frames/factor),lower,upper);
        std::optional<std::int64_t> snapped;
        if (request.snap_enabled) {
            auto targets=snap_ticks(*sequence,ids,*playhead,request.maximum_items);
            if (!targets) return std::unexpected(targets.error());
            long double best=std::numeric_limits<long double>::infinity();
            // A vertical move can retain its original time even though the
            // selected edges are excluded from the ordinary snap targets.
            if (!changed_tracks.empty()) {
                const auto distance=std::abs(desired*request.pixels_per_frame);
                if (distance<=request.tolerance_pixels) {
                    best=distance;delta=0;snapped=*std::ranges::min_element(edges);
                }
            }
            for (const auto edge:edges) {
                const auto wanted=static_cast<long double>(edge)+desired/factor;
                const auto at=std::lower_bound(targets->begin(),targets->end(),wanted,
                    [](std::int64_t value,long double target){return static_cast<long double>(value)<target;});
                const auto consider=[&](std::int64_t target) {
                    const auto candidate=target-edge;
                    if (candidate<lower || candidate>upper) return;
                    const auto distance=std::abs((static_cast<long double>(candidate)*factor-desired)*request.pixels_per_frame);
                    if (distance<=request.tolerance_pixels &&
                        (!snapped || distance<best || (distance==best && target<*snapped))) {
                        best=distance;delta=candidate;snapped=target;
                    }
                };
                if (at!=targets->end()) consider(*at);
                if (at!=targets->begin()) consider(*std::prev(at));
            }
        }
        for (std::size_t i=0;i<split_transitions.size();++i)
            if (split_transitions[i] && (delta || (*destinations)[i]!=i))
                return std::unexpected("Move both endpoints of an existing sequence transition together");
        if (!request.overwrite && (delta || !changed_tracks.empty())) {
            using Range=std::pair<std::int64_t,std::int64_t>;
            std::vector<std::vector<Range>> occupied(sequence->tracks.size());
            std::vector<bool> used(sequence->tracks.size());
            for (std::size_t i=0;i<destinations->size();++i)
                if (selected_tracks[i] && (delta || (*destinations)[i]!=i)) used[(*destinations)[i]]=true;
            for (std::size_t i=0;i<sequence->tracks.size();++i) if (used[i]) {
                auto& ranges=occupied[i];
                std::visit([&](const auto& typed) {
                    for (const auto& clip:typed.clips) if (!ids.contains(clip.properties.id)) {
                        const auto range=clip.properties.timelineRange;
                        ranges.emplace_back(range.start,range.start+range.duration);
                    }
                },sequence->tracks[i]);
                std::ranges::sort(ranges);
                std::vector<Range> merged;
                for (const auto& range:ranges) {
                    if (!merged.empty() && range.first<=merged.back().second)
                        merged.back().second=std::max(merged.back().second,range.second);
                    else merged.push_back(range);
                }
                ranges=std::move(merged);
            }
            for (std::size_t i=0;i<sequence->tracks.size();++i) {
                if (!selected_tracks[i] || (!delta && (*destinations)[i]==i)) continue;
                bool collision=false;
                const auto& ranges=occupied[(*destinations)[i]];
                std::visit([&](const auto& typed) {
                    for (const auto& clip:typed.clips) if (ids.contains(clip.properties.id)) {
                        const auto range=clip.properties.timelineRange;
                        const auto first=range.start+delta,last=first+range.duration;
                        const auto found=std::lower_bound(ranges.begin(),ranges.end(),first,
                            [](const auto& item,std::int64_t value){return item.second<=value;});
                        if (found!=ranges.end() && found->first<last) {collision=true;return;}
                    }
                },sequence->tracks[i]);
                if (collision) return std::unexpected("The destination overlaps another sequence clip");
            }
        }
        SequenceClipMovePlan result{delta,static_cast<double>(static_cast<long double>(delta)*factor),{},
                                    std::move(changed_tracks)};
        if (snapped) result.snapped_frame=frame_of(*sequence,*snapped,factor);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the sequence move");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot plan the sequence move: ")+error.what());
    }
}

namespace {
using TickInterval=std::pair<std::int64_t,std::int64_t>;

// Remove only the intervals covered by the incoming clips. A surviving piece
// retains the original content domain, including effects, markers and audio
// fades; the content window supplies its new visible offset. New fragments own
// deterministic sequence-local identities. Link groups retain their original
// member where possible and are dissolved only when fewer than two survive.
// Every value belongs to the detached candidate; errors publish nothing.
std::expected<void,std::string> overwrite_sequence_destinations(
    TimelineSequence& sequence,const IdSet& selected,
    const std::unordered_map<std::string_view,std::size_t>& destinations,
    std::int64_t delta,std::size_t maximum) {
    std::vector<std::vector<TickInterval>> incoming(sequence.tracks.size());
    std::unordered_set<std::string> used_ids;
    for (std::size_t i=0;i<sequence.tracks.size();++i) std::visit([&](const auto& track) {
        const auto destination=destinations.find(track.properties.id);
        const auto target=destination==destinations.end() ? i : destination->second;
        for (const auto& clip:track.clips) {
            used_ids.insert(clip.properties.id);
            if (selected.contains(clip.properties.id) && (delta || target!=i)) {
                const auto range=clip.properties.timelineRange;
                incoming[target].emplace_back(range.start+delta,range.start+delta+range.duration);
            }
        }
    },sequence.tracks[i]);
    for (auto& ranges:incoming) {
        std::ranges::sort(ranges);
        std::vector<TickInterval> merged;
        for (const auto& range:ranges) {
            if (!merged.empty() && range.first<=merged.back().second)
                merged.back().second=std::max(merged.back().second,range.second);
            else merged.push_back(range);
        }
        ranges=std::move(merged);
    }
    struct Endpoints final {std::optional<std::string> first,last;};
    std::unordered_set<std::string> removed;
    std::size_t work=0,serial=0;
    std::string error;
    for (std::size_t i=0;i<sequence.tracks.size();++i) {
        if (incoming[i].empty()) continue;
        const auto& ranges=incoming[i];
        std::visit([&](auto& track) {
            using Clip=typename std::remove_reference_t<decltype(track.clips)>::value_type;
            std::vector<Clip> kept;kept.reserve(track.clips.size());
            std::unordered_map<std::string,Endpoints> affected;
            for (const auto& clip:track.clips) {
                const auto& original=clip.properties;
                if (selected.contains(original.id)) {kept.push_back(clip);continue;}
                const auto first=original.timelineRange.start;
                const auto last=first+original.timelineRange.duration;
                auto at=std::lower_bound(ranges.begin(),ranges.end(),first,
                    [](const TickInterval& range,std::int64_t value){return range.second<=value;});
                if (at==ranges.end() || at->first>=last) {kept.push_back(clip);continue;}
                std::vector<TickInterval> pieces;
                auto cursor=first;
                for (;at!=ranges.end() && at->first<last;++at) {
                    if (++work>maximum) {error="Sequence overwrite exceeds the work budget";return;}
                    if (at->first>cursor) pieces.emplace_back(cursor,std::min(at->first,last));
                    cursor=std::max(cursor,at->second);
                    if (cursor>=last) break;
                }
                if (cursor<last) pieces.emplace_back(cursor,last);
                Endpoints endpoints;
                for (std::size_t n=0;n<pieces.size();++n) {
                    auto copy=clip;
                    auto& value=copy.properties;
                    auto window=value.contentWindow.value_or(TimelineClipContentWindow{0,original.timelineRange.duration});
                    const auto offset=pieces[n].first-first;
                    if (offset>0 && window.offsetTicks>std::numeric_limits<std::int64_t>::max()-offset) {
                        error="Sequence overwrite content offset overflows";return;
                    }
                    window.offsetTicks+=offset;
                    value.contentWindow=window;
                    value.timelineRange={pieces[n].first,pieces[n].second-pieces[n].first};
                    if (n) {
                        do {
                            if (++work>maximum) {error="Sequence overwrite identity budget exceeded";return;}
                            value.id=original.id+"-overwrite-"+std::to_string(++serial);
                        } while (!used_ids.insert(value.id).second);
                        value.linkGroupId.clear();value.syncGroupId.clear();
                    }
                    if (pieces[n].first==first) endpoints.first=value.id;
                    if (pieces[n].second==last) endpoints.last=value.id;
                    kept.push_back(std::move(copy));
                }
                if (pieces.empty()) removed.insert(original.id);
                affected.emplace(original.id,std::move(endpoints));
            }
            if (!error.empty()) return;
            track.clips=std::move(kept);
            std::erase_if(track.transitions,[&](TimelineTransition& transition) {
                if (transition_moves(transition,selected)) return false;
                const auto begin=transition.timelineRange.start;
                const auto end=begin+transition.timelineRange.duration;
                const auto at=std::lower_bound(ranges.begin(),ranges.end(),begin,
                    [](const TickInterval& range,std::int64_t value){return range.second<=value;});
                if (at!=ranges.end() && at->first<end) return true;
                if (const auto found=affected.find(transition.fromClipId);found!=affected.end()) {
                    if (!found->second.last) return true;
                    transition.fromClipId=*found->second.last;
                }
                if (const auto found=affected.find(transition.toClipId);found!=affected.end()) {
                    if (!found->second.first) return true;
                    transition.toClipId=*found->second.first;
                }
                return false;
            });
        },sequence.tracks[i]);
        if (!error.empty()) return std::unexpected(error);
    }
    std::unordered_set<std::string> unlinked;
    for (auto& group:sequence.linkGroups) {
        std::erase_if(group.clipIds,[&](const std::string& id){return removed.contains(id);});
        if (group.clipIds.size()<2)
            for (const auto& id:group.clipIds) unlinked.insert(id);
    }
    std::erase_if(sequence.linkGroups,[](const TimelineLinkGroup& group){return group.clipIds.size()<2;});
    if (!unlinked.empty()) for (auto& track:sequence.tracks) std::visit([&](auto& typed) {
        for (auto& clip:typed.clips) if (unlinked.contains(clip.properties.id)) clip.properties.linkGroupId.clear();
    },track);
    return {};
}
} // namespace

std::expected<SequenceClipMoveResult,std::string>
move_sequence_clips(const SequenceClipMoveRequest& request) {
    const auto plan=plan_sequence_clip_move(request);
    if (!plan) return std::unexpected(plan.error());
    try {
        auto candidate=request.project;
        auto* sequence=findTimelineSequence(candidate,request.sequence_id);
        if (!sequence) return std::unexpected("The sequence is unavailable");
        IdSet ids;ids.reserve(request.clip_ids.size());
        for (const auto& id:request.clip_ids) ids.insert(id);
        std::unordered_map<std::string_view,std::size_t> track_indices;
        for (std::size_t i=0;i<sequence->tracks.size();++i)
            track_indices.emplace(timelineTrackProperties(sequence->tracks[i]).id,i);
        std::unordered_map<std::string_view,std::size_t> destinations;
        for (const auto& [source,target]:plan->track_destinations) {
            const auto found=track_indices.find(target);
            if (found==track_indices.end()) return std::unexpected("The sequence destination track is unavailable");
            destinations.emplace(source,found->second);
        }
        if (request.overwrite && (plan->delta_ticks || !plan->track_destinations.empty())) {
            const auto overwritten=overwrite_sequence_destinations(*sequence,ids,destinations,
                                                                    plan->delta_ticks,request.maximum_items);
            if (!overwritten) return std::unexpected(overwritten.error());
        }
        std::vector<std::pair<std::size_t,TimelineClip>> clips;
        std::vector<std::pair<std::size_t,TimelineTransition>> transitions;
        for (std::size_t i=0;i<sequence->tracks.size();++i) std::visit([&](auto& typed) {
            const auto found=destinations.find(typed.properties.id);
            if (found==destinations.end()) {
                for (auto& clip:typed.clips) if (ids.contains(clip.properties.id))
                    clip.properties.timelineRange.start+=plan->delta_ticks;
                for (auto& transition:typed.transitions) if (transition_moves(transition,ids))
                    transition.timelineRange.start+=plan->delta_ticks;
                return;
            }
            const auto destination=found->second;
            using Clip=typename std::remove_reference_t<decltype(typed.clips)>::value_type;
            std::vector<Clip> kept;kept.reserve(typed.clips.size());
            for (auto& clip:typed.clips) {
                if (!ids.contains(clip.properties.id)) {kept.push_back(std::move(clip));continue;}
                clip.properties.timelineRange.start+=plan->delta_ticks;
                clips.emplace_back(destination,TimelineClip{std::move(clip)});
            }
            typed.clips=std::move(kept);
            std::vector<TimelineTransition> remaining;remaining.reserve(typed.transitions.size());
            for (auto& transition:typed.transitions) {
                if (!transition_moves(transition,ids)) {remaining.push_back(std::move(transition));continue;}
                transition.timelineRange.start+=plan->delta_ticks;
                transitions.emplace_back(destination,std::move(transition));
            }
            typed.transitions=std::move(remaining);
        },sequence->tracks[i]);
        for (auto& [destination,clip]:clips) std::visit([&](auto& typed,auto& item) {
            using Clip=typename std::remove_reference_t<decltype(typed.clips)>::value_type;
            if constexpr (std::is_same_v<Clip,std::remove_cvref_t<decltype(item)>>)
                typed.clips.push_back(std::move(item));
        },sequence->tracks[destination],clip);
        for (auto& [destination,transition]:transitions)
            std::visit([&](auto& typed){typed.transitions.push_back(std::move(transition));},sequence->tracks[destination]);
        if (!validateTimelineProject(candidate).ok()) return std::unexpected("The moved sequence failed validation");
        return SequenceClipMoveResult{std::move(candidate),*plan};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to move sequence clips");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot move sequence clips: ")+error.what());
    }
}
} // namespace congregation::native

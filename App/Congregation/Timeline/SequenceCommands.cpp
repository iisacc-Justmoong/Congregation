#include "SequenceCommands.h"
#include <iiSDKCore/Core/Text/Utf8.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
// Check a finite authority before copying a project or traversing its clips.
// The validated SDK model remains the authority for IDs and relationships.
bool within_budget(const TimelineProject& project,std::size_t maximum) noexcept {
    std::size_t count=0;
    const auto charge=[&](std::size_t amount) {
        if (amount>maximum-count) return false;
        count+=amount;return true;
    };
    if (!maximum || !charge(project.sequences.size()) || !charge(project.mediaSources.size())) return false;
    for (const auto& sequence:project.sequences) {
        if (!charge(sequence.tracks.size()) || !charge(sequence.linkGroups.size())) return false;
        for (const auto& group:sequence.linkGroups) if (!charge(group.clipIds.size())) return false;
        for (const auto& track:sequence.tracks) {
            if (track.valueless_by_exception()) return false;
            const bool fits=std::visit([&](const auto& typed){
                return charge(typed.clips.size()) && charge(typed.transitions.size());
            },track);
            if (!fits) return false;
        }
    }
    return true;
}
std::vector<const TimelineClipProperties*> ordered_clips(const TimelineSequence& sequence) {
    std::vector<const TimelineClipProperties*> result;
    for (const auto& track:sequence.tracks)
        std::visit([&](const auto& typed){for (const auto& clip:typed.clips) result.push_back(&clip.properties);},track);
    return result;
}
std::expected<std::vector<std::string>,std::string>
select_sequence_clips(const SequenceSelectionRequest& request);
}

std::expected<iiSharedCanvas::TimelineProject,std::string>
plan_sequence_command(const SequenceCommandRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) ||
        request.clip_ids.size()>request.maximum_items || request.track_ids.size()>request.maximum_items ||
        request.split_targets.size()>request.maximum_items || request.split_links.size()>request.maximum_items)
        return std::unexpected("The sequence exceeds the supplied work budget");
    if (request.sequence_id.empty() || !findTimelineSequence(request.project,request.sequence_id))
        return std::unexpected("The sequence is unavailable");
    try {
        TimelineProjectPlan plan;
        switch (request.command) {
        case SequenceCommand::split:
            plan=TimelineSplitPlan{}(request.project,request.sequence_id,request.split_targets,
                                     request.split_links,request.playhead_ticks);break;
        case SequenceCommand::extend_start:
        case SequenceCommand::extend_end:
            plan=TimelineExtendToPlayheadPlan{}(request.project,request.sequence_id,request.clip_ids,
                request.command==SequenceCommand::extend_start ? TimelineClipEdge::Start : TimelineClipEdge::End,
                request.playhead_ticks);break;
        case SequenceCommand::close_gap:
            plan=TimelineGapClosePlan{}(request.project,request.sequence_id,request.track_ids,request.range);break;
        case SequenceCommand::lift:
            plan=TimelineLiftPlan{}(request.project,request.sequence_id,request.track_ids,request.range,request.id_prefix);break;
        case SequenceCommand::extract:
            plan=TimelineExtractPlan{}(request.project,request.sequence_id,request.track_ids,request.range,request.id_prefix);break;
        case SequenceCommand::make_subsequence:
            plan=SubsequenceExtractor{}(request.project,request.sequence_id,request.range,
                request.new_sequence_id,SubsequenceMode::Copy,request.id_prefix);break;
        }
        if (!plan.ok()) return std::unexpected(plan.error.empty() ? "The sequence command failed" : std::move(plan.error));
        return std::move(*plan.project);
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the sequence edit");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence edit exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot plan the sequence edit: ")+error.what());
    }
}

std::expected<iiSharedCanvas::TimelineProject,std::string>
plan_default_sequence_transitions(const SequenceDefaultTransitionRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.id_prefix.empty() ||
        request.id_prefix.size()>128 || request.selected_clip_ids.size()>request.maximum_items ||
        request.target_track_ids.size()>request.maximum_items || !request.video_frames || !request.audio_milliseconds)
        return std::unexpected("Invalid transition policy or sequence work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        if (!validateTimelineProject(request.project).ok()) return std::unexpected("The sequence project is invalid");
        std::unordered_set<std::string_view> selected,targets,known,identities;
        for (const auto* clip:ordered_clips(*sequence)) known.insert(clip->id);
        std::size_t validation_cost=request.project.sequences.size()+request.project.mediaSources.size();
        for (const auto& item:request.project.sequences) {
            validation_cost+=item.tracks.size()+item.linkGroups.size();
            for (const auto& group:item.linkGroups) validation_cost+=group.clipIds.size();
            for (const auto& track:item.tracks) std::visit([&](const auto& typed) {
                validation_cost+=typed.clips.size()+typed.transitions.size();
                if (item.id==sequence->id) for (const auto& transition:typed.transitions) identities.insert(transition.id);
            },track);
        }
        for (const auto& id:request.selected_clip_ids)
            if (!known.contains(id) || !selected.insert(id).second)
                return std::unexpected("A selected transition clip is unknown or duplicated");
        for (const auto& id:request.target_track_ids)
            if (!findTimelineTrack(*sequence,id) || !targets.insert(id).second)
                return std::unexpected("A transition target track is unknown or duplicated");
        if (request.scope==SequenceDefaultTransitionScope::selection && selected.empty())
            return std::unexpected("Select adjacent clips before applying default transitions");
        if (request.scope!=SequenceDefaultTransitionScope::selection && selected.empty() && targets.empty())
            return std::unexpected("Target a sequence track before applying a transition");

        SequenceProjection clock{};clock.time_base=sequence->timeBase;clock.frame_rate=sequence->editingFrameRate;
        clock.start_ticks=0;clock.duration_ticks=std::numeric_limits<std::int64_t>::max();
        const auto video_duration=sequence_frame_to_ticks(clock,request.video_frames);
        const auto one_frame=sequence_frame_to_ticks(clock,1);
        clock.frame_rate={1000,1};
        const auto audio_duration=sequence_frame_to_ticks(clock,request.audio_milliseconds);
        if (!video_duration || !audio_duration || !one_frame || *video_duration<=0 || *audio_duration<=0 || *one_frame<=0)
            return std::unexpected("The transition duration cannot be represented in sequence ticks");

        struct Placement {std::string track;TimelineTransition transition;std::uint64_t distance=0;};
        std::vector<Placement> placements;
        for (const auto& track:sequence->tracks) std::visit([&](const auto& typed) {
            using Track=std::decay_t<decltype(typed)>;
            if constexpr (std::is_same_v<Track,TimelineVideoTrack> || std::is_same_v<Track,TimelineAudioTrack>) {
                constexpr bool video=std::is_same_v<Track,TimelineVideoTrack>;
                if ((request.scope==SequenceDefaultTransitionScope::video && !video) ||
                    (request.scope==SequenceDefaultTransitionScope::audio && video)) return;
                if (request.scope!=SequenceDefaultTransitionScope::selection && selected.empty() &&
                    !targets.contains(typed.properties.id)) return;
                std::vector<const TimelineClipProperties*> clips;clips.reserve(typed.clips.size());
                for (const auto& clip:typed.clips) clips.push_back(&clip.properties);
                std::ranges::stable_sort(clips,{},[](const auto* value){return value->timelineRange.start;});
                const auto duration=video ? *video_duration : *audio_duration;
                const auto policy=DefaultTransitionPolicy{}(video ? TimelineStreamKind::Video : TimelineStreamKind::Audio,duration);
                if (!policy.ok()) throw std::runtime_error(policy.error);
                auto add=[&](const TimelineClipProperties* from,const TimelineClipProperties* to,std::int64_t cut) {
                    const bool left=from && selected.contains(from->id),right=to && selected.contains(to->id);
                    if (request.scope==SequenceDefaultTransitionScope::selection && !(left && right)) return;
                    if (request.scope!=SequenceDefaultTransitionScope::selection && !selected.empty() && !(left || right)) return;
                    const auto distance=cut>=request.playhead_ticks ?
                        std::uint64_t(cut)-std::uint64_t(request.playhead_ticks) :
                        std::uint64_t(request.playhead_ticks)-std::uint64_t(cut);
                    if (selected.empty() && distance>std::uint64_t(*one_frame)) return;
                    TimelineTransition transition;transition.typeId=policy.typeId;transition.name=video ? "Cross Dissolve" : "Constant Power";
                    transition.fromClipId=from ? from->id : "";transition.toClipId=to ? to->id : "";
                    if (from && to) {
                        const auto before=duration/2,after=duration-before;
                        if (before>from->timelineRange.duration || after>to->timelineRange.duration ||
                            cut<std::numeric_limits<std::int64_t>::min()+before ||
                            cut>std::numeric_limits<std::int64_t>::max()-after)
                            throw std::runtime_error("The default transition exceeds an adjacent clip");
                        transition.timelineRange={cut-before,duration};
                    } else if (from) {
                        if (duration>from->timelineRange.duration || cut<std::numeric_limits<std::int64_t>::min()+duration)
                            throw std::runtime_error("The default transition exceeds its clip");
                        transition.alignment=TimelineTransitionAlignment::EndAtCut;transition.timelineRange={cut-duration,duration};
                    } else {
                        if (duration>to->timelineRange.duration || cut>std::numeric_limits<std::int64_t>::max()-duration)
                            throw std::runtime_error("The default transition exceeds its clip");
                        transition.alignment=TimelineTransitionAlignment::StartAtCut;transition.timelineRange={cut,duration};
                    }
                    if (placements.size()>=request.maximum_items) throw std::runtime_error("Transition placement exceeds the work budget");
                    placements.push_back({typed.properties.id,std::move(transition),distance});
                };
                for (std::size_t i=0;i<clips.size();++i) {
                    const auto* clip=clips[i];const auto& range=clip->timelineRange;
                    if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration)
                        throw std::runtime_error("A sequence clip has invalid timing");
                    const auto end=range.start+range.duration;
                    const bool touching_previous=i && clips[i-1]->timelineRange.start+clips[i-1]->timelineRange.duration==range.start;
                    const bool touching_next=i+1<clips.size() && clips[i+1]->timelineRange.start==end;
                    if (!touching_previous && request.scope!=SequenceDefaultTransitionScope::selection) add(nullptr,clip,range.start);
                    if (touching_next) add(clip,clips[i+1],end);
                    else if (request.scope!=SequenceDefaultTransitionScope::selection) add(clip,nullptr,end);
                }
            }
        },track);
        if (placements.empty()) return std::unexpected("No eligible edit is selected or near the playhead");
        if (selected.empty()) {
            // Each targeted track receives its nearest cut; ties use timeline order.
            std::unordered_map<std::string,std::uint64_t> nearest;
            for (const auto& item:placements) {
                const auto found=nearest.find(item.track);
                if (found==nearest.end() || item.distance<found->second) nearest[item.track]=item.distance;
            }
            std::unordered_set<std::string> retained;
            std::erase_if(placements,[&](const auto& item){
                return item.distance!=nearest.at(item.track) || !retained.insert(item.track).second;
            });
        }
        // The SDK validates and copies the whole project for each placement.
        // Bound that repeated traversal, including the transitions added by
        // this request, before starting the first detached placement.
        if (placements.size()>request.maximum_items-validation_cost ||
            placements.size()>request.maximum_items/(validation_cost+placements.size()))
            return std::unexpected("Default transition placement exceeds the work budget");
        TimelineProject result=request.project;
        for (std::size_t i=0;i<placements.size();++i) {
            auto& item=placements[i];item.transition.id=request.id_prefix+"-transition-"+std::to_string(i+1);
            if (identities.contains(item.transition.id)) return std::unexpected("A generated transition identity already exists");
            auto next=TimelineTransitionPlacement{}(result,request.sequence_id,item.track,item.transition);
            if (!next.ok()) return std::unexpected(next.error.empty() ? "Cannot place the default transition" : next.error);
            result=std::move(*next.project);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan default transitions");
    } catch (const std::length_error&) {
        return std::unexpected("Default transitions exceed a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot plan default transitions: ")+error.what());
    }
}

std::expected<SequenceSplitIdentities,std::string> prepare_sequence_split(const SequenceSplitRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.clip_ids.empty() ||
        request.clip_ids.size()>request.maximum_items || request.id_prefix.empty() || request.id_prefix.size()>128)
        return std::unexpected("Invalid split identities or sequence work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        if (!validateTimelineProject(request.project).ok()) return std::unexpected("The sequence project is invalid");
        const auto clips=ordered_clips(*sequence);
        std::unordered_set<std::string_view> known,selected,links;
        for (const auto* clip:clips) known.insert(clip->id);
        for (const auto& group:sequence->linkGroups) links.insert(group.id);
        for (const auto& id:request.clip_ids)
            if (!known.contains(id) || !selected.insert(id).second)
                return std::unexpected("A split clip is unknown or duplicated");
        SequenceSplitIdentities result;result.clips.reserve(selected.size());
        for (const auto* clip:clips) {
            if (!selected.contains(clip->id)) continue;
            const auto& range=clip->timelineRange;
            if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration ||
                request.cut_ticks<=range.start || request.cut_ticks>=range.start+range.duration)
                return std::unexpected("The playhead must lie inside every selected split clip");
            auto id=request.id_prefix+"-clip-"+std::to_string(result.clips.size()+1);
            if (known.contains(id) || links.contains(id)) return std::unexpected("A generated split clip identity already exists");
            result.clips.push_back({clip->id,std::move(id)});
        }
        for (const auto& group:sequence->linkGroups) {
            const auto count=std::ranges::count_if(group.clipIds,[&](const auto& id){return selected.contains(id);});
            if (!count) continue;
            if (std::size_t(count)!=group.clipIds.size())
                return std::unexpected("Split all linked clips together");
            auto id=request.id_prefix+"-link-"+std::to_string(result.links.size()+1);
            if (links.contains(id) || known.contains(id)) return std::unexpected("A generated split link identity already exists");
            result.links.push_back({group.id,std::move(id)});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare sequence split identities");
    } catch (const std::length_error&) {
        return std::unexpected("Sequence split identities exceed a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot prepare the sequence split: ")+error.what());
    }
}

namespace {
std::expected<std::vector<std::string>,std::string>
select_sequence_clips(const SequenceSelectionRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.current.size()>request.maximum_items ||
        request.requested.size()>request.maximum_items)
        return std::unexpected("The sequence selection exceeds the supplied work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        if (!validateTimelineProject(request.project).ok()) return std::unexpected("The sequence project is invalid");
        const auto clips=ordered_clips(*sequence);
        std::unordered_set<std::string_view> known,selected;
        known.reserve(clips.size());selected.reserve(clips.size());
        for (const auto* clip:clips)
            if (clip->id.empty() || !known.insert(clip->id).second)
                return std::unexpected("The sequence contains duplicate clip identities");
        const auto add=[&](std::span<const std::string> values) {
            std::unordered_set<std::string_view> unique;
            for (const auto& id:values)
                if (!known.contains(id) || !unique.insert(id).second) return false;
                else selected.insert(id);
            return true;
        };
        if ((request.additive && !add(request.current)) || !add(request.requested))
            return std::unexpected("A selected sequence clip is unknown or duplicated");
        if (request.linked) {
            for (const auto& group:sequence->linkGroups) {
                const bool includes=std::ranges::any_of(group.clipIds,[&](const auto& id){return selected.contains(id);});
                if (includes) for (const auto& id:group.clipIds) {
                    if (!known.contains(id)) return std::unexpected("A linked sequence clip is unavailable");
                    selected.insert(id);
                }
            }
        }
        std::vector<std::string> result;result.reserve(selected.size());
        for (const auto* clip:clips) if (selected.contains(clip->id)) result.push_back(clip->id);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to select sequence clips");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence selection exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot select sequence clips: ")+error.what());
    }
}
}
std::expected<std::vector<std::string>,std::string>
SequenceSelectionPlanner::execute(const SequenceSelectionRequest& request) const {
    return select_sequence_clips(request);
}

std::expected<std::vector<std::string>,std::string>
SequencePlayheadSelection::execute(const SequencePlayheadSelectionRequest& request) const {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.track_ids.size()>request.maximum_items)
        return std::unexpected("The sequence selection exceeds the supplied work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        std::unordered_set<std::string_view> tracks;
        for (const auto& id:request.track_ids)
            if (id.empty() || !tracks.insert(id).second) return std::unexpected("Invalid target track identity");
        std::size_t found=0;std::vector<std::string> selected;
        for (const auto& track:sequence->tracks) {
            if (!tracks.contains(timelineTrackProperties(track).id)) continue;
            ++found;
            std::visit([&](const auto& typed) {
                for (const auto& clip:typed.clips) {
                    const auto& range=clip.properties.timelineRange;
                    if (range.duration>0 && range.start<=request.playhead_ticks &&
                        range.start<=std::numeric_limits<std::int64_t>::max()-range.duration &&
                        request.playhead_ticks<range.start+range.duration)
                        selected.push_back(clip.properties.id);
                }
            },track);
        }
        if (found!=tracks.size()) return std::unexpected("A target sequence track is unavailable");
        return select_sequence_clips({request.project,request.sequence_id,{},selected,false,
                                      request.linked,request.maximum_items});
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to select sequence clips");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence selection exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot select sequence clips: ")+error.what());
    }
}

std::expected<SequenceProjection,std::string> project_sequence(const SequenceProjectionRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.selected_clip_ids.size()>request.maximum_items)
        return std::unexpected("The sequence projection exceeds the supplied work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        if (!validateTimelineProject(request.project).ok()) return std::unexpected("The sequence project is invalid");
        std::unordered_set<std::string_view> selected,known;
        const auto clips=ordered_clips(*sequence);
        known.reserve(clips.size());
        for (const auto* clip:clips) known.insert(clip->id);
        for (const auto& id:request.selected_clip_ids)
            if (!selected.insert(id).second || !known.contains(id))
                return std::unexpected("A projected selection is unknown or duplicated");
        std::unordered_set<std::string> before,after;
        if (request.show_through_edits) {
            // The SDK currently looks up each track and scans its transitions
            // for each adjacent clip. Bound that work before invoking it.
            auto remaining=request.maximum_items;
            const auto tracks=sequence->tracks.size();
            if (tracks && tracks>remaining/tracks) return std::unexpected("Through-edit detection exceeds its work budget");
            remaining-=tracks*tracks;
            bool affordable=true;
            for (const auto& track:sequence->tracks) std::visit([&](const auto& typed) {
                if (!typed.clips.empty() && typed.transitions.size()>remaining/typed.clips.size()) {affordable=false;return;}
                remaining-=typed.clips.size()*typed.transitions.size();
            },track);
            if (!affordable) return std::unexpected("Through-edit detection exceeds its work budget");
            std::vector<std::string> track_ids;track_ids.reserve(sequence->tracks.size());
            for (const auto& track:sequence->tracks) track_ids.push_back(timelineTrackProperties(track).id);
            auto edits=ThroughEditDetector{}(request.project,request.sequence_id,track_ids);
            if (!edits.ok()) return std::unexpected(edits.error);
            for (const auto& edit:edits.edits) { after.insert(edit.fromClipId);before.insert(edit.toClipId); }
        }
        SequenceProjection result{sequence->id,sequence->name,sequence->timeBase,sequence->editingFrameRate,
                                  sequence->startTicks,sequence->durationTicks,sequence->workArea,{}};
        result.tracks.reserve(sequence->tracks.size());
        const auto frame=[&](std::int64_t tick) {
            // Subtract integer ticks before conversion: on platforms where
            // long double has double precision, converting two large absolute
            // timestamps first can erase a small, valid clip duration.
            if (tick<sequence->startTicks) return std::numeric_limits<double>::quiet_NaN();
            const auto difference=std::uint64_t(tick)-std::uint64_t(sequence->startTicks);
            const long double offset=static_cast<long double>(difference);
            return static_cast<double>(offset*sequence->timeBase.numerator*sequence->editingFrameRate.numerator /
                (static_cast<long double>(sequence->timeBase.denominator)*sequence->editingFrameRate.denominator));
        };
        for (const auto& track:sequence->tracks) {
            const auto& properties=timelineTrackProperties(track);
            SequenceTrackProjection row{properties.id,properties.name,timelineTrackKind(track),properties.enabled,
                                        properties.locked,properties.muted,{}};
            bool valid=true;
            std::visit([&](const auto& typed) {
                row.clips.reserve(typed.clips.size());
                for (const auto& clip:typed.clips) {
                    const auto& p=clip.properties;const auto& range=p.timelineRange;
                    if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration) {
                        valid=false;return;
                    }
                    const auto first=frame(range.start),end=frame(range.start+range.duration);
                    if (!std::isfinite(first) || !std::isfinite(end) || end<=first) {valid=false;return;}
                    auto label=p.name;
                    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(clip)>,TimelineSubtitleClip>)
                        if (!clip.text.empty()) label=clip.text;
                    row.clips.push_back({p.id,p.name,p.linkGroupId,range.start,range.duration,first,end,p.enabled,
                                         selected.contains(p.id),before.contains(p.id),after.contains(p.id),std::move(label)});
                }
                row.transitions.reserve(typed.transitions.size());
                for (const auto& transition:typed.transitions) {
                    const auto& range=transition.timelineRange;
                    if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration) {
                        valid=false;return;
                    }
                    const auto first=frame(range.start),end=frame(range.start+range.duration);
                    if (!std::isfinite(first) || !std::isfinite(end) || end<=first) {valid=false;return;}
                    row.transitions.push_back({transition.id,transition.name,transition.typeId,
                        transition.fromClipId,transition.toClipId,range.start,range.duration,first,end,transition.enabled});
                }
            },track);
            if (!valid) return std::unexpected("The sequence timing cannot be represented in the view");
            result.tracks.push_back(std::move(row));
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to project the sequence");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence projection exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot project the sequence: ")+error.what());
    }
}

std::expected<std::int64_t,std::string_view>
sequence_frame_to_ticks(const SequenceProjection& sequence,std::uint64_t frame) noexcept {
    if (!sequence.frame_rate.numerator || !sequence.frame_rate.denominator ||
        !sequence.time_base.numerator || !sequence.time_base.denominator || sequence.duration_ticks<0)
        return std::unexpected("Invalid sequence time base or frame rate");
    const std::uint64_t divisor=std::uint64_t(sequence.frame_rate.numerator)*sequence.time_base.numerator;
    auto offset=frame/divisor;
    auto remainder=frame%divisor;
    // Compute (remainder * factor) / divisor with modular additions, so
    // neither the numerator nor its intermediate product needs 128-bit types.
    const auto multiply_fraction=[divisor](std::uint64_t value,std::uint32_t factor,
                                            std::uint64_t& whole,std::uint64_t& fraction) noexcept {
        whole=0;fraction=0;
        const auto add_mod=[divisor](std::uint64_t a,std::uint64_t b,std::uint64_t& out) noexcept {
            if (a>=divisor-b) {out=a-(divisor-b);return std::uint64_t{1};}
            out=a+b;return std::uint64_t{0};
        };
        for (int bit=31;bit>=0;--bit) {
            std::uint64_t next=0;
            const auto carry=add_mod(fraction,fraction,next);
            if (whole>(std::numeric_limits<std::uint64_t>::max()-carry)/2) return false;
            whole=whole*2+carry;fraction=next;
            if ((factor>>bit)&1u) {
                const auto increment=add_mod(fraction,value,next);
                if (whole==std::numeric_limits<std::uint64_t>::max() && increment) return false;
                whole+=increment;fraction=next;
            }
        }
        return true;
    };
    for (const auto factor:{sequence.frame_rate.denominator,sequence.time_base.denominator}) {
        if (offset>std::numeric_limits<std::uint64_t>::max()/factor)
            return std::unexpected("The sequence frame exceeds the tick range");
        offset*=factor;
        std::uint64_t extra=0,next=0;
        if (!multiply_fraction(remainder,factor,extra,next) ||
            extra>std::numeric_limits<std::uint64_t>::max()-offset)
            return std::unexpected("The sequence frame exceeds the tick range");
        offset+=extra;remainder=next;
    }
    if (remainder && remainder>=divisor-remainder) {
        if (offset==std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The sequence frame exceeds the tick range");
        ++offset;
    }
    if (offset>std::uint64_t(sequence.duration_ticks))
        return std::unexpected("The frame lies outside the sequence");
    if (sequence.start_ticks>=0) {
        if (offset>std::uint64_t(std::numeric_limits<std::int64_t>::max()-sequence.start_ticks))
            return std::unexpected("The sequence frame exceeds the tick range");
        return sequence.start_ticks+std::int64_t(offset);
    }
    const auto magnitude=std::uint64_t(-(sequence.start_ticks+1))+1;
    if (offset>=magnitude) {
        const auto positive=offset-magnitude;
        if (positive>std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            return std::unexpected("The sequence frame exceeds the tick range");
        return std::int64_t(positive);
    }
    const auto negative=magnitude-offset;
    if (negative==std::uint64_t(std::numeric_limits<std::int64_t>::max())+1)
        return std::numeric_limits<std::int64_t>::min();
    return -std::int64_t(negative);
}

std::expected<std::optional<iiSharedCanvas::TimelineTickRange>,std::string>
sequence_gap_at_playhead(const SequenceGapRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.track_ids.empty() ||
        request.track_ids.size()>request.maximum_items ||
        request.track_ids.size()>request.maximum_items/request.track_ids.size())
        return std::unexpected("Invalid sequence gap targets or work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence) return std::unexpected("The sequence is unavailable");
    try {
        if (!validateTimelineProject(request.project).ok()) return std::unexpected("The sequence project is invalid");
        const auto gaps=TimelineGapIndex{}(*sequence,request.track_ids);
        if (!gaps.ok()) return std::unexpected(gaps.error);
        std::optional<TimelineTickRange> common;
        for (const auto& id:request.track_ids) {
            const auto found=std::ranges::find_if(gaps.gaps,[&](const auto& gap) {
                return gap.trackId==id && gap.range.duration>0 &&
                    gap.range.start<=std::numeric_limits<std::int64_t>::max()-gap.range.duration &&
                    gap.range.start<=request.playhead_ticks && request.playhead_ticks<gap.range.start+gap.range.duration;
            });
            if (found==gaps.gaps.end()) return std::optional<TimelineTickRange>{};
            if (!common) common=found->range;
            else {
                const auto start=std::max(common->start,found->range.start);
                const auto end=std::min(common->start+common->duration,found->range.start+found->range.duration);
                if (end<=start) return std::optional<TimelineTickRange>{};
                common=TimelineTickRange{start,end-start};
            }
        }
        return common;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to find the sequence gap");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot find the sequence gap: ")+error.what());
    }
}

std::expected<std::optional<int>,std::string>
navigate_sequence_gap(const SequenceGapNavigationRequest& request) {
    using namespace iiSharedCanvas;
    const auto projection=project_sequence({request.project,request.sequence_id,{},false,request.maximum_items});
    if (!projection) return std::unexpected(projection.error());
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence || request.frame>std::uint64_t(std::numeric_limits<int>::max()))
        return std::unexpected("The sequence playhead is unavailable");
    if (!sequence_frame_to_ticks(*projection,request.frame))
        return std::unexpected("The sequence playhead is outside its duration");
    if (!request.all_tracks && request.track_ids.empty())
        return std::unexpected("Select at least one sequence track");
    try {
        TimelineSequence combined;
        const TimelineSequence* indexed=sequence;
        std::vector<std::string> tracks=request.track_ids;
        if (request.all_tracks) {
            combined.startTicks=sequence->startTicks;combined.durationTicks=sequence->durationTicks;
            TimelineVideoTrack track;track.properties.id="combined-sequence-occupancy";
            for (const auto& item:sequence->tracks) std::visit([&](const auto& typed) {
                for (const auto& clip:typed.clips) {
                    TimelineVideoClip occupied;occupied.properties.timelineRange=clip.properties.timelineRange;
                    track.clips.push_back(std::move(occupied));
                }
            },item);
            tracks={track.properties.id};combined.tracks.emplace_back(std::move(track));indexed=&combined;
        } else if (tracks.size()>request.maximum_items ||
                   tracks.size()>request.maximum_items/tracks.size()) {
            return std::unexpected("The sequence gap index exceeds the work budget");
        }
        const auto gaps=TimelineGapIndex{}(*indexed,tracks);
        if (!gaps.ok()) return std::unexpected(gaps.error);
        std::optional<int> best;
        const auto frame_numerator=std::uint64_t(projection->time_base.numerator)*projection->frame_rate.numerator;
        const auto frame_denominator=std::uint64_t(projection->time_base.denominator)*projection->frame_rate.denominator;
        if (!frame_numerator || !frame_denominator) return std::unexpected("The sequence frame rate is invalid");
        // A Premiere gap spans at least one complete edit frame. Compare using
        // an exact ceiling instead of multiplying a potentially huge duration.
        const auto minimum_ticks=frame_denominator/frame_numerator+(frame_denominator%frame_numerator!=0);
        auto remaining=request.maximum_items;
        for (const auto& gap:gaps.gaps) {
            if (gap.range.duration<=0 || gap.range.start<sequence->startTicks ||
                std::uint64_t(gap.range.duration)<minimum_ticks ||
                gap.range.start>std::numeric_limits<std::int64_t>::max()-gap.range.duration) continue;
            const auto end=gap.range.start+gap.range.duration;
            // Coarse tick grids can map hundreds of adjacent display frames
            // to one tick; a fixed number of local corrections misses the
            // first displayable frame. Search the whole bounded frame domain.
            constexpr std::size_t search_cost=32;
            if (remaining<search_cost) return std::unexpected("Sequence gap navigation exceeds the supplied work budget");
            remaining-=search_cost;
            std::uint64_t low=0,high=std::uint64_t(std::numeric_limits<int>::max())+1;
            while (low<high) {
                const auto middle=low+(high-low)/2;
                const auto tick=sequence_frame_to_ticks(*projection,middle);
                if (!tick || *tick>=gap.range.start) high=middle;
                else low=middle+1;
            }
            if (low>std::uint64_t(std::numeric_limits<int>::max())) continue;
            const auto tick=sequence_frame_to_ticks(*projection,low);
            if (!tick || *tick<gap.range.start || *tick>=end) continue;
            const auto value=static_cast<int>(low);
            if ((!request.previous && low>request.frame && (!best || value<*best)) ||
                (request.previous && low<request.frame && (!best || value>*best))) best=value;
        }
        return best;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for sequence gap navigation");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot navigate sequence gaps: ")+error.what());
    }
}

// The candidate is detached and validated before publication. The generated
// source and clip use the same sequence time base, with no implicit retiming.
std::expected<SequenceCaptionInsertPlan,std::string>
plan_sequence_caption_insert(const SequenceCaptionInsertRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.sequence_id.empty() ||
        request.track_id.empty() || request.clip_id.empty() || request.clip_id.size()>128 ||
        request.text.empty() || request.text.size()>SerializationLimits{}.maximumStringBytes ||
        request.text.find('\0')!=std::string::npos || !ii::core::valid_utf8(request.text) ||
        !request.duration_milliseconds)
        return std::unexpected("Invalid caption identity, text, duration or work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence || !validateTimelineProject(request.project).ok() || sequence->durationTicks<=0 ||
        sequence->startTicks>std::numeric_limits<std::int64_t>::max()-sequence->durationTicks)
        return std::unexpected("The sequence project or duration is invalid");
    const auto* track=std::get_if<TimelineSubtitleTrack>(findTimelineTrack(*sequence,request.track_id));
    if (!track || track->properties.locked) return std::unexpected("Select an unlocked caption track");
    const auto end=sequence->startTicks+sequence->durationTicks;
    if (request.playhead_ticks<sequence->startTicks || request.playhead_ticks>=end)
        return std::unexpected("Place the playhead inside the sequence");
    try {
        SequenceProjection clock{};clock.time_base=sequence->timeBase;clock.frame_rate={1000,1};
        clock.start_ticks=0;clock.duration_ticks=std::numeric_limits<std::int64_t>::max();
        const auto requested=sequence_frame_to_ticks(clock,request.duration_milliseconds);
        if (!requested || *requested<=0) return std::unexpected("The caption duration cannot be represented in sequence ticks");
        auto available=end-request.playhead_ticks;
        for (const auto& clip:track->clips) {
            const auto start=clip.properties.timelineRange.start;
            const auto duration=clip.properties.timelineRange.duration;
            if (duration<=0 || start>std::numeric_limits<std::int64_t>::max()-duration)
                return std::unexpected("An existing caption has an invalid range");
            if (start<=request.playhead_ticks && request.playhead_ticks<start+duration)
                return std::unexpected("The playhead is inside an existing caption");
            if (start>request.playhead_ticks && start<end)
                available=std::min(available,start-request.playhead_ticks);
        }
        const auto duration=std::min(*requested,available);
        if (duration<=0) return std::unexpected("There is no caption gap at the playhead");
        auto candidate=request.project;
        TimelineSubtitleClip clip;
        clip.properties.id=request.clip_id;
        clip.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,sequence->timeBase,{}};
        clip.properties.timelineRange={request.playhead_ticks,duration};
        clip.properties.sourceRange={0,duration};
        clip.text=request.text;
        TimelineEditor editor(candidate);
        const auto inserted=editor.insertClip(request.sequence_id,request.track_id,std::move(clip));
        if (!inserted.ok()) return std::unexpected(inserted.message.empty() ? "Cannot add the caption" : inserted.message);
        if (!within_budget(candidate,request.maximum_items)) return std::unexpected("The caption exceeds the supplied work budget");
        return SequenceCaptionInsertPlan{std::move(candidate),request.clip_id,request.playhead_ticks,duration};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to add a caption");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot add the caption: ")+error.what());
    }
}

std::expected<SequenceCaptionSplitPlan,std::string>
plan_sequence_caption_split(const SequenceCaptionSplitRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.track_id.empty())
        return std::unexpected("Invalid caption track or sequence work budget");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    const auto* track=sequence ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(*sequence,request.track_id)) : nullptr;
    if (!track || track->properties.locked) return std::unexpected("Select an unlocked caption track");
    try {
        std::vector<std::string> crossing;
        for (const auto& clip:track->clips) {
            const auto range=clip.properties.timelineRange;
            if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration)
                return std::unexpected("An existing caption has an invalid range");
            if (range.start<request.playhead_ticks && request.playhead_ticks<range.start+range.duration)
                crossing.push_back(clip.properties.id);
        }
        if (crossing.size()!=1) return std::unexpected("Place the playhead inside one caption on the active track");
        auto identities=prepare_sequence_split({request.project,request.sequence_id,request.id_prefix,
                                                 crossing,request.playhead_ticks,request.maximum_items});
        if (!identities) return std::unexpected(identities.error());
        const auto right=identities->clips.front().rightClipId;
        SequenceCommandRequest command{request.project,request.sequence_id,SequenceCommand::split};
        command.maximum_items=request.maximum_items;command.playhead_ticks=request.playhead_ticks;
        command.split_targets=std::move(identities->clips);command.split_links=std::move(identities->links);
        auto candidate=plan_sequence_command(command);
        if (!candidate) return std::unexpected(candidate.error());
        if (!within_budget(*candidate,request.maximum_items))
            return std::unexpected("The split caption exceeds the supplied work budget");
        return SequenceCaptionSplitPlan{std::move(*candidate),std::move(crossing.front()),right};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to split a caption");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot split the caption: ")+error.what());
    }
}

// Selection, appearance and source compatibility are validated on borrowed
// input before a detached candidate is built. Nothing is published here.
std::expected<SequenceCaptionMergePlan,std::string>
plan_sequence_caption_merge(const SequenceCaptionMergeRequest& request) {
    using namespace iiSharedCanvas;
    if (!within_budget(request.project,request.maximum_items) || request.clip_ids.size()<2 ||
        request.clip_ids.size()>request.maximum_items || !request.maximum_text_bytes)
        return std::unexpected("Select at least two captions within the supplied work budgets");
    const auto* sequence=findTimelineSequence(request.project,request.sequence_id);
    if (!sequence || !validateTimelineProject(request.project).ok())
        return std::unexpected("The sequence project is unavailable or invalid");
    try {
        std::unordered_set<std::string_view> ids;
        for (const auto& id:request.clip_ids)
            if (id.empty() || !ids.insert(id).second) return std::unexpected("Caption identities must be unique");
        const TimelineSubtitleTrack* owner=nullptr;
        std::vector<const TimelineSubtitleClip*> selected;
        for (const auto& item:sequence->tracks) {
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            if (!track) continue;
            std::vector<const TimelineSubtitleClip*> matches;
            for (const auto& clip:track->clips) if (ids.contains(clip.properties.id)) matches.push_back(&clip);
            if (!matches.empty()) {
                if (owner || matches.size()!=ids.size())
                    return std::unexpected("Select captions on the same track");
                owner=track;selected=std::move(matches);
            }
        }
        if (!owner || owner->properties.locked || selected.size()!=ids.size())
            return std::unexpected("Select captions on one unlocked track");
        std::ranges::sort(selected,{},[](const auto* clip){return clip->properties.timelineRange.start;});
        const auto& first=*selected.front();
        const auto* source=std::get_if<TimelineGeneratedReference>(&first.properties.source);
        if (!source || source->generatorId!="text" || !source->parameters.empty() ||
            source->kind!=TimelineStreamKind::Subtitle || source->timeBase!=sequence->timeBase)
            return std::unexpected("Only plain generated text captions in the sequence time base can be merged");
        auto first_properties=first.properties;
        const auto basic=[](const TimelineSubtitleClip& clip) {
            const auto& p=clip.properties;
            return p.enabled && clip.markup.empty() && !clip.text.empty() && p.linkGroupId.empty() &&
                p.syncGroupId.empty() && p.timeMap.empty() && p.effects.empty() && p.markers.empty() &&
                p.metadata.empty() && !p.contentWindow && p.loopMode==TimelineLoopMode::None &&
                p.playbackRate==TimelineRational{1,1} &&
                p.sourceRange.duration==p.timelineRange.duration;
        };
        if (!basic(first)) return std::unexpected("Caption metadata or source timing cannot be merged safely");
        for (const auto& group:sequence->linkGroups)
            for (const auto& id:group.clipIds)
                if (ids.contains(id)) return std::unexpected("Linked captions cannot be merged safely");
        for (const auto& transition:owner->transitions)
            if (ids.contains(transition.fromClipId) || ids.contains(transition.toClipId))
                return std::unexpected("Captions with transitions cannot be merged safely");
        std::string text;
        const auto whitespace=[](char value){return value==' ' || value=='\n' || value=='\r' || value=='\t';};
        auto last_end=first.properties.timelineRange.start;
        for (const auto* clip:selected) {
            auto properties=clip->properties;
            properties.id=first_properties.id;properties.timelineRange=first_properties.timelineRange;
            properties.sourceRange=first_properties.sourceRange;
            if (!basic(*clip) || clip->style!=first.style || properties!=first_properties ||
                clip->properties.timelineRange.start<last_end)
                return std::unexpected("Caption appearance, timing or metadata cannot be merged safely");
            const bool separator=!text.empty() && !whitespace(text.back()) && !whitespace(clip->text.front());
            if (text.size()>request.maximum_text_bytes || (separator && text.size()==request.maximum_text_bytes) ||
                clip->text.size()>request.maximum_text_bytes-text.size()-(separator ? 1u : 0u))
                return std::unexpected("Merged caption text exceeds the supplied byte budget");
            if (separator) text.push_back(' ');
            text+=clip->text;
            last_end=clip->properties.timelineRange.start+clip->properties.timelineRange.duration;
        }
        const auto start=first.properties.timelineRange.start;
        for (const auto& clip:owner->clips)
            if (!ids.contains(clip.properties.id) && clip.properties.timelineRange.start<last_end &&
                clip.properties.timelineRange.start+clip.properties.timelineRange.duration>start)
                return std::unexpected("Another caption lies between the selected segments");
        auto candidate=request.project;
        auto* editable=findTimelineSequence(candidate,request.sequence_id);
        auto* track=editable ? std::get_if<TimelineSubtitleTrack>(findTimelineTrack(*editable,owner->properties.id)) : nullptr;
        if (!track) return std::unexpected("The caption track is unavailable");
        const auto merged_id=first.properties.id;
        for (auto& clip:track->clips) if (clip.properties.id==merged_id) {
            clip.text=std::move(text);
            clip.properties.timelineRange.duration=last_end-start;
            clip.properties.sourceRange.start=0;
            clip.properties.sourceRange.duration=last_end-start;
        }
        std::erase_if(track->clips,[&](const auto& clip){return clip.properties.id!=merged_id && ids.contains(clip.properties.id);});
        if (!validateTimelineProject(candidate).ok()) return std::unexpected("The merged caption is invalid");
        return SequenceCaptionMergePlan{std::move(candidate),merged_id};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to merge captions");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot merge captions: ")+error.what());
    }
}

// The sequence projection validates the complete project and work budget.
// Each candidate is checked against exact tick conversion so fractional frame
// rates never seek outside a caption's half-open interval.
std::expected<std::optional<int>,std::string>
navigate_sequence_caption(const SequenceCaptionNavigationRequest& request) {
    using namespace iiSharedCanvas;
    const auto projection=project_sequence({request.project,request.sequence_id,{},false,request.maximum_items});
    if (!projection) return std::unexpected(projection.error());
    if (request.frame>std::uint64_t(std::numeric_limits<int>::max()))
        return std::unexpected("The sequence playhead is unavailable");
    const auto current=sequence_frame_to_ticks(*projection,request.frame);
    if (!current) return std::unexpected(std::string(current.error()));
    std::optional<int> best;
    auto remaining=request.maximum_items;
    for (const auto& track:projection->tracks) {
        if (track.kind!=TimelineStreamKind::Subtitle || !track.enabled) continue;
        for (const auto& clip:track.clips) {
            if (!clip.enabled || clip.duration_ticks<=0 ||
                clip.start_ticks>std::numeric_limits<std::int64_t>::max()-clip.duration_ticks) continue;
            const auto end=clip.start_ticks+clip.duration_ticks;
            if (request.previous ? end>*current : clip.start_ticks<=*current) continue;
            // Tick rounding can map many display frames to one tick. Binary
            // search the complete integer frame domain instead of assuming a
            // fixed number of corrections near a floating-point estimate.
            constexpr std::size_t search_cost=32;
            if (remaining<search_cost) return std::unexpected("Caption navigation exceeds the supplied work budget");
            remaining-=search_cost;
            std::uint64_t low=0,high=std::uint64_t(std::numeric_limits<int>::max())+1;
            while (low<high) {
                const auto middle=low+(high-low)/2;
                const auto tick=sequence_frame_to_ticks(*projection,middle);
                if (!tick || *tick>=clip.start_ticks) high=middle;
                else low=middle+1;
            }
            if (low>std::uint64_t(std::numeric_limits<int>::max())) continue;
            const auto tick=sequence_frame_to_ticks(*projection,low);
            if (!tick || *tick<clip.start_ticks || *tick>=end) continue;
            const auto value=static_cast<int>(low);
            if ((!request.previous && low>request.frame && (!best || value<*best)) ||
                (request.previous && low<request.frame && (!best || value>*best))) best=value;
        }
    }
    return best;
}
} // namespace congregation::native

#include "SequenceFramePlan.h"
#include "SequenceCommands.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <unordered_set>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// A sequence frame is a nonnegative offset from its sequence's signed start.
// Cancel factors before multiplication and compare quotient/remainder rather
// than floating absolute timestamps. Every range is half-open and arithmetic
// outside the bounded representation fails before a partial plan is returned.
struct FrameClock final {
    std::int64_t start;
    std::uint64_t whole,remainder,divisor;
};
// Produce a detached exact offset. The caller owns its sequence and no state
// is changed; an invalid time base or overflowing integer budget throws.
[[nodiscard]] FrameClock frame_clock(const TimelineSequence& sequence,std::uint64_t frame) {
    std::array<std::uint64_t,3> n{frame,sequence.editingFrameRate.denominator,sequence.timeBase.denominator};
    std::array<std::uint64_t,2> d{sequence.editingFrameRate.numerator,sequence.timeBase.numerator};
    if (!d[0] || !d[1]) throw std::invalid_argument("The sequence frame time is invalid");
    for (auto& a:n) for (auto& b:d) {const auto g=std::gcd(a,b);a/=g;b/=g;}
    const auto multiply=[](std::uint64_t a,std::uint64_t b) {
        if (b && a>std::numeric_limits<std::uint64_t>::max()/b)
            throw std::overflow_error("Sequence frame time exceeds its integer budget");
        return a*b;
    };
    const auto offset=multiply(multiply(n[0],n[1]),n[2]),divisor=multiply(d[0],d[1]);
    return {sequence.startTicks,offset/divisor,offset%divisor,divisor};
}
// Compare a borrowed clock with one signed tick without signed subtraction or
// floating conversion. Both inputs are immutable and no resource is touched.
[[nodiscard]] int compare_frame_tick(const FrameClock& clock,std::int64_t tick) noexcept {
    if (tick<clock.start) return 1;
    const auto delta=std::uint64_t(tick)-std::uint64_t(clock.start);
    if (clock.whole<delta) return -1;
    return clock.whole>delta || clock.remainder ? 1 : 0;
}
// Apply half-open range semantics. Invalid or overflowing ranges fail rather
// than being silently clamped; the clock and range remain unchanged.
[[nodiscard]] bool frame_contains(const FrameClock& clock,TimelineTickRange range) {
    if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration)
        throw std::invalid_argument("A sequence frame range is invalid");
    return compare_frame_tick(clock,range.start)>=0 && compare_frame_tick(clock,range.start+range.duration)<0;
}
// Project the frame into a clip's original content coordinates. Integer
// subtraction precedes fraction conversion, so large signed sequence origins
// and transition handles do not lose their position. Overflow rejects the plan.
[[nodiscard]] SequenceEffectTime clip_effect_time(const FrameClock& clock,const TimelineClipProperties& clip) {
    if (clock.whole>std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
        clip.timelineRange.start<clock.start)
        throw std::overflow_error("The clip effect time exceeds its integer budget");
    const auto clip_start=std::uint64_t(clip.timelineRange.start)-std::uint64_t(clock.start);
    const auto magnitude=clock.whole>=clip_start ? clock.whole-clip_start : clip_start-clock.whole;
    if (magnitude>std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        throw std::overflow_error("The clip effect time exceeds its integer budget");
    auto whole=clock.whole>=clip_start ? std::int64_t(magnitude) : -std::int64_t(magnitude);
    const auto offset=clip.contentWindow ? clip.contentWindow->offsetTicks : 0;
    if ((offset>0 && whole>std::numeric_limits<std::int64_t>::max()-offset) ||
        (offset<0 && whole<std::numeric_limits<std::int64_t>::min()-offset))
        throw std::overflow_error("The clip content time exceeds its integer budget");
    whole+=offset;
    return {whole,clock.remainder,clock.divisor};
}

// Resolve the optional SDK track map once per track and frame. Its public
// rational contract is checked before conversion; a valid mapped gap is an
// empty result. No document state or external resource is changed.
[[nodiscard]] std::optional<SequenceEffectTime> track_effect_time(const FrameClock& clock,
                                                                    const TimelineTrackProperties& track) {
    if (clock.whole>std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        throw std::overflow_error("The track effect time exceeds its integer budget");
    const SequenceEffectTime local{std::int64_t(clock.whole),clock.remainder,clock.divisor};
    if (!track.effectTimeMap || std::ranges::none_of(track.effects,[](const auto& effect) {
            return effect.enabled && !effect.bypass;
        })) return local;
    const auto common=std::gcd(clock.remainder,clock.divisor);
    const auto denominator=clock.divisor/common,remainder=clock.remainder/common;
    const auto limit=std::uint64_t(std::numeric_limits<std::int64_t>::max());
    if (remainder>limit || clock.whole>(limit-remainder)/denominator)
        throw std::overflow_error("The mapped track effect time exceeds its rational budget");
    const auto mapped=TrackEffectTimeMapper{}(track,{std::int64_t(clock.whole*denominator+remainder),denominator});
    if (!mapped.ok()) throw std::invalid_argument(mapped.error);
    if (!mapped.sourceTime) return std::nullopt;
    const auto value=*mapped.sourceTime;
    if (value.numerator<0 || !value.denominator)
        throw std::invalid_argument("The mapped track effect time is invalid");
    const auto numerator=std::uint64_t(value.numerator);
    return SequenceEffectTime{std::int64_t(numerator/value.denominator),
                              numerator%value.denominator,value.denominator};
}
// Convert the exact offset within an active transition to a bounded rendering
// phase. Invalid ranges and unrepresentable phases throw before publication.
[[nodiscard]] double transition_phase(const FrameClock& clock,TimelineTickRange range) {
    if (!frame_contains(clock,range)) throw std::invalid_argument("The sequence transition frame is outside its range");
    const auto integral=range.start>=clock.start
        ? static_cast<long double>(clock.whole-(std::uint64_t(range.start)-std::uint64_t(clock.start)))
        : static_cast<long double>(clock.whole)+static_cast<long double>(std::uint64_t(clock.start)-std::uint64_t(range.start));
    const auto value=(integral+static_cast<long double>(clock.remainder)/clock.divisor)/range.duration;
    if (!std::isfinite(value)) throw std::invalid_argument("The sequence transition phase is invalid");
    return double(std::clamp(value,0.L,1.L));
}
} // namespace

std::expected<SequenceFramePlan,std::string> plan_sequence_frame(const SequenceFrameRequest& request) {
    if (!request.document.sequenceProject || !request.maximum_matches || !request.maximum_media_bytes ||
        request.maximum_matches>request.maximum_items)
        return std::unexpected("Invalid sequence frame request or work budget");
    const auto& project=*request.document.sequenceProject;
    const auto* root=findTimelineSequence(project,request.sequence_id);
    if (!root) return std::unexpected("The sequence is unavailable");
    try {
        // Projection validates the entire project and item budget before any
        // detached media or caption snapshot can be published.
        auto valid=project_sequence({project,request.sequence_id,{},false,request.maximum_items});
        if (!valid) return std::unexpected(valid.error());
        SequenceFramePlan result{request.sequence_id,request.frame,root->canvasExtent,{},{}};
        result.sequences.reserve(project.sequences.size());
        for (const auto& sequence:project.sequences) {
            SequenceFrameSequence snapshot{sequence.id,sequence.canvasExtent,{}};
            snapshot.track_order.reserve(sequence.tracks.size());
            for (const auto& track:sequence.tracks) snapshot.track_order.push_back(timelineTrackProperties(track).id);
            result.sequences.push_back(std::move(snapshot));
        }
        std::unordered_set<std::string> charged_media;
        std::uint64_t charged_bytes=0;
        std::size_t work=0;
        const auto charge=[&](std::size_t amount) {
            if (amount>request.maximum_items-work) throw std::length_error("Sequence frame planning exceeds its work budget");
            work+=amount;
        };
        // Each stage owns the copied effect records. Charge their nested
        // collections for every contributing clip before making that copy.
        const auto charge_effects=[&](const std::vector<TimelineEffect>& effects) {
            charge(effects.size());
            for (const auto& effect:effects) {
                charge(effect.parameters.size());charge(effect.automation.size());
                charge(effect.inputIds.size());charge(effect.metadata.size());
                for (const auto& curve:effect.automation) charge(curve.keyframes.size());
            }
        };
        std::vector<SequenceFrameStage> path;
        // The planner owns the returned snapshots. Recursion only borrows the
        // immutable project during this call; every branch is charged to the
        // same work, match and media limits, including empty child sequences.
        std::function<void(const TimelineSequence&,std::uint64_t,std::size_t)> visit;
        visit=[&](const TimelineSequence& sequence,std::uint64_t frame,std::size_t depth) {
            if (depth>64) throw std::length_error("Nested sequence depth exceeds its budget");
            charge(1+sequence.tracks.size());
            const auto clock=frame_clock(sequence,frame);
            if (!frame_contains(clock,{sequence.startTicks,sequence.durationTicks}))
                throw std::invalid_argument("A nested sequence frame is outside its duration");
            auto captions=select_sequence_frame_captions(sequence,frame,frame,request.maximum_items);
            if (!captions) throw std::runtime_error(captions.error());
            charge(captions->size());
            if (depth==0) result.captions=std::move(*captions);
            else {
                charge(path.size()+1);
                result.nested_frames.push_back({sequence.id,frame,path,std::move(*captions)});
            }
            const bool solo=std::ranges::any_of(sequence.tracks,[](const auto& item) {
                const auto* video=std::get_if<TimelineVideoTrack>(&item);
                return video && video->properties.enabled && video->properties.solo;
            });
            for (const auto& item:sequence.tracks) {
                const auto* video=std::get_if<TimelineVideoTrack>(&item);
                if (!video || !video->properties.enabled || video->properties.muted || (solo && !video->properties.solo)) continue;
                charge(video->clips.size()+video->transitions.size());
                // Resolve only when this track contributes a clip; unrelated
                // empty tracks must not prevent an otherwise valid frame.
                std::optional<std::optional<SequenceEffectTime>> track_time;
                const TimelineTransition* transition=nullptr;
                for (const auto& candidate:video->transitions) if (candidate.enabled && frame_contains(clock,candidate.timelineRange)) {
                    if (transition) throw std::invalid_argument("Overlapping sequence transitions are unsupported");
                    if (candidate.typeId!="builtin.cross-dissolve" || !candidate.parameters.empty() || !candidate.automation.empty())
                        throw std::invalid_argument("The active sequence transition is unsupported");
                    for (const auto* endpoint:{&candidate.fromClipId,&candidate.toClipId}) {
                        if (endpoint->empty()) continue;
                        charge(video->clips.size());
                        const auto found=std::ranges::find_if(video->clips,[&](const auto& clip) {
                            return clip.properties.id==*endpoint && clip.properties.enabled;
                        });
                        if (found==video->clips.end())
                            throw std::invalid_argument("The active transition endpoint is unavailable");
                    }
                    transition=&candidate;
                }
                const double phase=transition ? transition_phase(clock,transition->timelineRange) : 0;
                for (const auto& clip:video->clips) {
                    const bool outgoing=transition && transition->fromClipId==clip.properties.id;
                    const bool incoming=transition && transition->toClipId==clip.properties.id;
                    if (!clip.properties.enabled || (!outgoing && !incoming && !frame_contains(clock,clip.properties.timelineRange))) continue;
                    if (outgoing && incoming) throw std::invalid_argument("A transition cannot use the same clip twice");
                    if (std::holds_alternative<TimelineGeneratedReference>(clip.properties.source))
                        throw std::invalid_argument("The active generated sequence clip requires a generator");
                    charge(1+video->transitions.size());
                    charge_effects(video->properties.effects);charge_effects(clip.properties.effects);
                    if (!track_time) {
                        if (video->properties.effectTimeMap &&
                            std::ranges::any_of(video->properties.effects,[](const auto& effect) {
                                return effect.enabled && !effect.bypass;
                            })) charge(video->properties.effectTimeMap->segments.size());
                        track_time.emplace(track_effect_time(clock,video->properties));
                    }
                    SequenceFrameStage stage{sequence.id,video->properties.id,video->properties,clip,video->transitions};
                    stage.effect_times=SequenceEffectTimes{clip_effect_time(clock,clip.properties),*track_time};
                    if (outgoing || incoming) stage.transition=SequenceFrameTransition{transition->id,phase,incoming};
                    const auto transition_id=stage.transition ? stage.transition->id : std::string{};
                    path.push_back(std::move(stage));
                    if (const auto* nested=std::get_if<TimelineSequenceReference>(&clip.properties.source)) {
                        if (nested->kind!=TimelineStreamKind::Video) throw std::invalid_argument("The nested sequence is not video");
                        auto matched=NestedSequenceFrameMatcher{}(project,sequence.id,video->properties.id,clip.properties.id,
                                                                  frame,transition_id,2);
                        if (!matched.ok()) throw std::runtime_error(matched.error);
                        for (auto& sample:matched.frames) {
                            const auto* child=findTimelineSequence(project,sample.sequenceId);
                            if (!child) throw std::invalid_argument("A nested sequence is unavailable");
                            path.back().child_interpolation=std::move(sample.interpolation);
                            visit(*child,sample.frameIndex,depth+1);
                        }
                    } else if (const auto* reference=std::get_if<TimelineMediaReference>(&clip.properties.source)) {
                        if (result.sources.size()>=request.maximum_matches)
                            throw std::length_error("Sequence frame matches exceed their budget");
                        auto matched=DirectSourceFrameMatcher{}(project,sequence.id,video->properties.id,clip.properties.id,
                            frame,transition_id,request.maximum_matches-result.sources.size());
                        if (!matched.ok()) throw std::runtime_error(matched.error);
                        for (auto& match:matched.matches) {
                            if (match.clipPath.size()!=1 || match.clipPath.front()!=clip.properties.id ||
                                match.mediaSourceId!=reference->mediaSourceId || match.streamId!=reference->streamId)
                                throw std::invalid_argument("A direct sequence source no longer resolves");
                            charge(path.size()+1);
                            std::vector<std::string> clip_path;clip_path.reserve(path.size());
                            std::vector<TimelineFrameInterpolation> interpolations;
                            for (const auto& part:path) {
                                clip_path.push_back(part.clip.properties.id);
                                if (part.child_interpolation) interpolations.push_back(*part.child_interpolation);
                            }
                            interpolations.insert(interpolations.end(),match.interpolationPath.begin(),match.interpolationPath.end());
                            match.clipPath=std::move(clip_path);match.interpolationPath=std::move(interpolations);
                            const auto* source=findTimelineMediaSource(project,match.mediaSourceId);
                            const auto* representation=source ? findTimelineMediaRepresentation(*source,match.representationId) : nullptr;
                            const TimelineVideoStream* stream=nullptr;
                            if (representation) for (const auto& candidate:representation->streams)
                                if (const auto* value=std::get_if<TimelineVideoStream>(&candidate);value && value->id==match.streamId) {
                                    stream=value;break;
                                }
                            if (!representation || !stream || representation->ownedMediaId.empty())
                                throw std::invalid_argument("A matched sequence source is not document-owned media");
                            const auto media=std::ranges::find(request.document.sequenceMedia,representation->ownedMediaId,
                                                               &TimelineOwnedMedia::id);
                            if (media==request.document.sequenceMedia.end() || !media->bytes)
                                throw std::invalid_argument("A matched sequence media asset is missing");
                            if (charged_media.insert(media->id).second) {
                                if (media->bytes->size()>request.maximum_media_bytes-charged_bytes)
                                    throw std::length_error("The sequence media exceeds the supplied byte budget");
                                charged_bytes+=media->bytes->size();
                            }
                            SequenceFrameSource entry{std::move(match),media->id,media->mediaType,media->bytes,*stream,path,{}};
                            if (!path.empty()) entry.transition=path.front().transition;
                            result.sources.push_back(std::move(entry));
                        }
                    } else throw std::invalid_argument("The sequence clip source is unsupported");
                    path.pop_back();
                }
            }
        };
        visit(*root,request.frame,0);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the sequence frame");
    } catch (const std::length_error& error) {
        return std::unexpected(error.what());
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot plan the sequence frame: ")+error.what());
    }
}
} // namespace congregation::native

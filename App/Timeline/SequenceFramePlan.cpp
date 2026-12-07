#include "SequenceFramePlan.h"
#include "SequenceCommands.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
std::expected<SequenceFramePlan,std::string> plan_sequence_frame(const SequenceFrameRequest& request) {
    using namespace iiSharedCanvas;
    if (!request.document.sequenceProject || !request.maximum_matches || !request.maximum_media_bytes ||
        request.maximum_matches>request.maximum_items)
        return std::unexpected("Invalid sequence frame request or work budget");
    const auto& project=*request.document.sequenceProject;
    const auto* root=findTimelineSequence(project,request.sequence_id);
    if (!root) return std::unexpected("The sequence is unavailable");
    try {
        // The shared projection checks project validity and its complete item
        // budget before any matcher or media snapshot can be published.
        auto valid=project_sequence({project,request.sequence_id,{},false,request.maximum_items});
        if (!valid) return std::unexpected(valid.error());
        // The matcher omits generated sources and transition handles. Examine
        // only reachable video sequences, and for the root only clips active
        // at this frame. Unrelated sequences or later edits must not prevent
        // an otherwise complete frame from being displayed. Nested timing is
        // conservative until the matcher exposes its intermediate positions.
        const long double root_position=static_cast<long double>(root->startTicks)+
            static_cast<long double>(request.frame)*root->editingFrameRate.denominator*root->timeBase.denominator/
            (static_cast<long double>(root->editingFrameRate.numerator)*root->timeBase.numerator);
        if (!std::isfinite(root_position)) return std::unexpected("The sequence frame time is invalid");
        const auto contains=[&](TimelineTickRange range) {
            const long double epsilon=std::max(1.L,std::abs(root_position))*std::numeric_limits<long double>::epsilon()*8;
            return root_position+epsilon>=range.start && root_position-epsilon<
                static_cast<long double>(range.start)+range.duration;
        };
        struct ActiveTransition final {std::string track;const TimelineTransition* value;double phase;};
        std::vector<ActiveTransition> active_transitions;
        std::vector<const TimelineSequence*> pending{root};
        std::unordered_set<std::string> visited;
        while (!pending.empty()) {
            const auto* sequence=pending.back();pending.pop_back();
            if (!visited.insert(sequence->id).second) continue;
            if (sequence!=root) for (const auto& track:sequence->tracks)
                if (const auto* subtitles=std::get_if<TimelineSubtitleTrack>(&track);
                    subtitles && subtitles->properties.enabled && !subtitles->properties.muted &&
                    std::ranges::any_of(subtitles->clips,[](const auto& clip){return clip.properties.enabled;}))
                    return std::unexpected("Nested sequence captions require nested subtitle timing");
            const bool solo=std::ranges::any_of(sequence->tracks,[](const auto& track) {
                const auto* video=std::get_if<TimelineVideoTrack>(&track);
                return video && video->properties.enabled && video->properties.solo;
            });
            for (const auto& track:sequence->tracks) {
                const auto* video=std::get_if<TimelineVideoTrack>(&track);
                if (!video || !video->properties.enabled || video->properties.muted || (solo && !video->properties.solo)) continue;
                for (const auto& transition:video->transitions) if (transition.enabled &&
                    (sequence!=root || contains(transition.timelineRange))) {
                    if (sequence!=root) return std::unexpected("Nested sequence transitions require a nested transition renderer");
                    if (transition.typeId!="builtin.cross-dissolve" || !transition.parameters.empty() ||
                        !transition.automation.empty() || transition.timelineRange.duration<=0)
                        return std::unexpected("The active sequence transition is unsupported");
                    const auto phase=(root_position-transition.timelineRange.start)/transition.timelineRange.duration;
                    if (!std::isfinite(phase))
                        return std::unexpected("The sequence transition phase is invalid");
                    active_transitions.push_back({video->properties.id,&transition,double(std::clamp(phase,0.L,1.L))});
                }
                for (const auto& clip:video->clips) {
                    const bool endpoint=sequence==root && std::ranges::any_of(active_transitions,[&](const auto& transition) {
                        return transition.track==video->properties.id &&
                            (transition.value->fromClipId==clip.properties.id || transition.value->toClipId==clip.properties.id);
                    });
                    if (!clip.properties.enabled || (sequence==root && !endpoint && !contains(clip.properties.timelineRange))) continue;
                    if (std::holds_alternative<TimelineGeneratedReference>(clip.properties.source))
                        return std::unexpected("The active generated sequence clip requires a generator");
                    if (const auto* nested=std::get_if<TimelineSequenceReference>(&clip.properties.source);
                        nested && nested->kind==TimelineStreamKind::Video) {
                        const auto* child=findTimelineSequence(project,nested->sequenceId);
                        if (!child) return std::unexpected("A nested sequence is unavailable");
                        pending.push_back(child);
                    }
                }
            }
        }
        auto matched=SourceFrameMatcher{}(project,request.sequence_id,request.frame,request.maximum_matches);
        if (!matched.ok()) return std::unexpected(matched.error);
        struct Matched final {TimelineSourceFrameMatch value;std::optional<SequenceFrameTransition> transition;};
        std::vector<Matched> contributions;contributions.reserve(matched.matches.size());
        for (auto& match:matched.matches) {
            const bool endpoint=!match.clipPath.empty() && std::ranges::any_of(active_transitions,[&](const auto& transition) {
                return match.clipPath.front()==transition.value->fromClipId || match.clipPath.front()==transition.value->toClipId;
            });
            if (!endpoint) contributions.push_back({std::move(match),{}});
        }
        for (const auto& transition:active_transitions) for (const bool incoming:{false,true}) {
            const auto& clip=incoming ? transition.value->toClipId : transition.value->fromClipId;
            if (clip.empty()) continue;
            if (contributions.size()>=request.maximum_matches) return std::unexpected("Sequence transition exceeds the match budget");
            auto endpoint=TransitionFrameMatcher{}(project,request.sequence_id,transition.track,transition.value->id,
                                                   clip,request.frame,request.maximum_matches-contributions.size());
            if (!endpoint.ok()) return std::unexpected(endpoint.error);
            for (auto& match:endpoint.matches) contributions.push_back({std::move(match),
                SequenceFrameTransition{transition.value->id,transition.phase,incoming}});
        }
        // Build one borrowed identity index per sequence. Each path lookup is
        // then constant-time instead of rescanning every clip for every match.
        using Owner=std::pair<const TimelineVideoTrack*,const TimelineVideoClip*>;
        std::unordered_map<std::string_view,std::unordered_map<std::string_view,Owner>> owners;
        std::unordered_map<std::string_view,bool> has_solo;
        owners.reserve(project.sequences.size());
        has_solo.reserve(project.sequences.size());
        for (const auto& sequence:project.sequences) {
            auto& index=owners[sequence.id];
            bool solo=false;
            for (const auto& track:sequence.tracks) if (const auto* video=std::get_if<TimelineVideoTrack>(&track)) {
                solo=solo || (video->properties.enabled && video->properties.solo);
                for (const auto& clip:video->clips)
                    if (!index.emplace(clip.properties.id,Owner{video,&clip}).second)
                        return std::unexpected("A sequence contains duplicate video clip identities");
            }
            has_solo.emplace(sequence.id,solo);
        }
        SequenceFramePlan result{request.sequence_id,request.frame,root->canvasExtent,{},{}};
        auto captions=select_sequence_frame_captions(*root,request.frame,request.frame,request.maximum_items);
        if (!captions) return std::unexpected(captions.error());
        result.captions=std::move(*captions);
        result.sequences.reserve(project.sequences.size());
        for (const auto& sequence:project.sequences) {
            SequenceFrameSequence snapshot{sequence.id,sequence.canvasExtent,{}};
            snapshot.track_order.reserve(sequence.tracks.size());
            for (const auto& track:sequence.tracks) snapshot.track_order.push_back(timelineTrackProperties(track).id);
            result.sequences.push_back(std::move(snapshot));
        }
        result.sources.reserve(contributions.size());
        std::unordered_set<std::string> charged_media;
        std::uint64_t charged_bytes=0;
        std::size_t charged_stages=0;
        for (auto& match:contributions) {
            SequenceFrameSource entry{std::move(match.value),{},{},{},{},{},std::move(match.transition)};
            const auto* sequence=root;
            bool muted=false;
            if (entry.match.clipPath.empty() || entry.match.clipPath.size()>request.maximum_items)
                return std::unexpected("A matched sequence clip path is invalid");
            entry.path.reserve(entry.match.clipPath.size());
            for (std::size_t index=0;index<entry.match.clipPath.size();++index) {
                const auto& id=entry.match.clipPath[index];
                const auto sequence_owners=owners.find(sequence->id);
                if (sequence_owners==owners.end()) return std::unexpected("A matched sequence is unavailable");
                const auto found=sequence_owners->second.find(id);
                if (found==sequence_owners->second.end()) return std::unexpected("A matched sequence clip path no longer resolves");
                const auto* owner=found->second.first;const auto* clip=found->second.second;
                if (!owner->properties.enabled || owner->properties.muted ||
                    (has_solo.at(sequence->id) && !owner->properties.solo)) {muted=true;break;}
                if (charged_stages>=request.maximum_items || owner->transitions.size()>request.maximum_items-charged_stages-1)
                    return std::unexpected("The sequence frame path exceeds the supplied work budget");
                charged_stages+=1+owner->transitions.size();
                entry.path.push_back({sequence->id,owner->properties.id,owner->properties,*clip,owner->transitions});
                if (index+1<entry.match.clipPath.size()) {
                    const auto* nested=std::get_if<TimelineSequenceReference>(&clip->properties.source);
                    if (!nested || nested->kind!=TimelineStreamKind::Video ||
                        !(sequence=findTimelineSequence(project,nested->sequenceId)))
                        return std::unexpected("A nested sequence clip path is invalid");
                } else {
                    const auto* leaf=std::get_if<TimelineMediaReference>(&clip->properties.source);
                    if (!leaf || leaf->mediaSourceId!=entry.match.mediaSourceId || leaf->streamId!=entry.match.streamId)
                        return std::unexpected("The matched sequence source changed");
                }
            }
            if (muted) continue;
            const auto* source=findTimelineMediaSource(project,entry.match.mediaSourceId);
            const auto* representation=source ? findTimelineMediaRepresentation(*source,entry.match.representationId) : nullptr;
            const TimelineVideoStream* stream=nullptr;
            if (representation) for (const auto& candidate:representation->streams)
                if (const auto* video=std::get_if<TimelineVideoStream>(&candidate);video && video->id==entry.match.streamId) {
                    stream=video;break;
                }
            if (!representation || !stream || representation->ownedMediaId.empty())
                return std::unexpected("A matched sequence source is not document-owned media");
            const auto media=std::ranges::find(request.document.sequenceMedia,representation->ownedMediaId,
                                                &TimelineOwnedMedia::id);
            if (media==request.document.sequenceMedia.end() || !media->bytes)
                return std::unexpected("A matched sequence media asset is missing");
            if (charged_media.insert(media->id).second) {
                if (media->bytes->size()>request.maximum_media_bytes-charged_bytes)
                    return std::unexpected("The sequence media exceeds the supplied byte budget");
                charged_bytes+=media->bytes->size();
            }
            entry.owned_media_id=media->id;entry.media_type=media->mediaType;entry.bytes=media->bytes;entry.stream=*stream;
            result.sources.push_back(std::move(entry));
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan the sequence frame");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence frame exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot plan the sequence frame: ")+error.what());
    }
}
} // namespace congregation::native

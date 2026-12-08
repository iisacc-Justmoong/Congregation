#include "SequenceAudioRender.h"
#include <Timeline/SequenceCommands.h>
#include <iiAudioProcessing>
#if CONGREGATION_VIDEO_IMPORT
#include <iiVisualCodec/VideoCodec.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace congregation::native {
#if CONGREGATION_VIDEO_IMPORT
namespace {
using namespace iiSharedCanvas;
namespace codec=ii::visual::video;
struct Failure final : std::runtime_error {using std::runtime_error::runtime_error;};
// Chunks retain their own timestamps. Adjacent timestamp quantization errors
// smaller than half one container tick are normalized to the preceding end;
// genuine gaps remain gaps and overlaps are rejected rather than reordered.
struct Decoded final {
    codec::Audio audio;
    std::vector<long double> starts,ends;
};
struct AudioSource final {
    const TimelineAudioStream* stream;
    const Decoded* decoded;
};
// A render and every nested sequence borrow the same input and share these
// counters and decoded media. No child can multiply the caller's authority or
// mutate the document; the whole context dies with the synchronous request.
struct AudioContext final {
    const SequenceAudioRequest& request;
    const TimelineProject& project;
    std::size_t decoded_bytes=0,media_bytes=0,work=0;
    std::unordered_set<std::string> counted_media;
    std::map<std::pair<std::string,std::uint32_t>,Decoded> decoded;
    std::unordered_map<const TimelineMediaReference*,AudioSource> sources;
    std::unordered_map<const TimelineSequenceReference*,const TimelineSequence*> sequences;
};
bool active(const std::vector<TimelineEffect>& effects) {
    return std::ranges::any_of(effects,[](const auto& effect){return effect.enabled && !effect.bypass;});
}
bool inside(long double value,TimelineTickRange range) noexcept {
    return value>=static_cast<long double>(range.start) &&
           value<static_cast<long double>(range.start)+range.duration;
}
// Resolve exactly the representation chosen by the document source, falling
// back in its declared order. Only owned bytes may reach the decoder.
std::pair<const TimelineMediaRepresentation*,const TimelineAudioStream*> stream_for(
    const TimelineProject& project,const TimelineMediaReference& reference) {
    const auto* source=findTimelineMediaSource(project,reference.mediaSourceId);
    if (!source) throw Failure("An audio media source is unavailable");
    std::vector<const TimelineMediaRepresentation*> ordered;
    const auto add=[&](const std::string& id) {
        const auto* representation=findTimelineMediaRepresentation(*source,id);
        if (representation && std::ranges::find(ordered,representation)==ordered.end()) ordered.push_back(representation);
    };
    add(source->activeRepresentationId);add(source->originalRepresentationId);
    for (const auto& representation:source->representations)
        if (std::ranges::find(ordered,&representation)==ordered.end()) ordered.push_back(&representation);
    for (const auto* representation:ordered) for (const auto& stream:representation->streams)
        if (const auto* audio=std::get_if<TimelineAudioStream>(&stream);audio && audio->id==reference.streamId)
            return {representation,audio};
    throw Failure("An audio source stream is unavailable");
}
// Linear interpolation is performed in the decoded sample grid, not in the
// rounded container timestamp grid. A genuine gap between decoded chunks is
// silence; times outside the decoded envelope still fail, so absent source
// handles cannot silently become audio. Inputs and result remain local.
double sample(const Decoded& decoded,long double seconds,std::uint32_t channel) {
    const auto found=std::upper_bound(decoded.starts.begin(),decoded.starts.end(),seconds);
    if (found==decoded.starts.begin()) throw Failure("Audio source time precedes decoded media");
    const auto index=std::size_t(found-decoded.starts.begin()-1);
    if (seconds>=decoded.ends[index]) {
        if (index+1<decoded.starts.size()) return 0;
        throw Failure("Audio source time exceeds decoded media");
    }
    const auto& block=decoded.audio.chunks[index];const auto channels=decoded.audio.channels;
    const auto position=(seconds-decoded.starts[index])*decoded.audio.sample_rate;
    if (!std::isfinite(position) || position<0) throw Failure("Audio source position is invalid");
    const auto frames=block.samples.size()/channels;
    const auto lower=std::min(std::size_t(position),frames-1);
    const auto upper=lower+1;const auto fraction=double(position-static_cast<long double>(lower));
    const double a=block.samples[lower*channels+channel];double b=a;
    if (upper<frames) b=block.samples[upper*channels+channel];
    else if (index+1<decoded.audio.chunks.size() && decoded.starts[index+1]==decoded.ends[index])
        b=decoded.audio.chunks[index+1].samples[channel];
    return a+(b-a)*std::clamp(fraction,0.,1.);
}

// Charge nested traversal against the same work allowance as the outer mix.
// Cancellation is observed before a child can consume more caller authority.
void charge(AudioContext& context,std::size_t amount=1) {
    if (context.request.cancelled && context.request.cancelled())
        throw Failure("Sequence audio rendering was cancelled");
    if (amount>context.request.policy.maximum_audio_work-context.work)
        throw Failure("Sequence audio mixing exceeds the supplied work budget");
    context.work+=amount;
}

// Decode each owned stream once across all levels. Timestamp normalization and
// all media/decoded-byte accounting are shared with the original root path.
AudioSource audio_source(AudioContext& context,const TimelineMediaReference& reference) {
    if (const auto existing=context.sources.find(&reference);existing!=context.sources.end()) return existing->second;
    const auto& request=context.request;const auto& policy=request.policy;
    charge(context,context.project.mediaSources.size());
    charge(context,request.document.sequenceMedia.size());
    const auto* media=findTimelineMediaSource(context.project,reference.mediaSourceId);
    if (media) {
        charge(context,media->representations.size());
        for (const auto& representation:media->representations) charge(context,representation.streams.size());
    }
    const auto [representation,stream]=stream_for(context.project,reference);
    if (representation->ownedMediaId.empty() || !stream->timeBase.numerator || !stream->timeBase.denominator ||
        (stream->channelLayout!="mono" && stream->channelLayout!="stereo") ||
        stream->channelCount!=(stream->channelLayout=="mono" ? 1u : 2u))
        throw Failure("The audio source format or ownership is unsupported");
    const auto owned=std::ranges::find(request.document.sequenceMedia,representation->ownedMediaId,&TimelineOwnedMedia::id);
    if (owned==request.document.sequenceMedia.end() || !owned->bytes || owned->bytes->empty() ||
        owned->bytes->size()>policy.maximum_input_bytes)
        throw Failure("A document-owned audio source is missing or too large");
    if (context.counted_media.insert(owned->id).second) {
        if (owned->bytes->size()>policy.maximum_media_bytes-context.media_bytes)
            throw Failure("Audio media exceeds the input budget");
        context.media_bytes+=owned->bytes->size();
    }
    const auto key=std::pair{owned->id,stream->streamIndex};
    auto found=context.decoded.find(key);
    if (found==context.decoded.end()) {
        if (context.decoded_bytes>=policy.maximum_audio_decoded_bytes) throw Failure("Audio decode budget exhausted");
        codec::AudioLimits limits{policy.maximum_input_bytes,policy.maximum_audio_decoded_bytes-context.decoded_bytes,
            policy.maximum_audio_decoded_bytes/sizeof(float),policy.maximum_items,policy.maximum_audio_packets};
        auto audio=codec::decode_audio(*owned->bytes,stream->streamIndex,limits,request.cancelled);
        if (!audio) throw Failure(audio.error().message);
        if (audio->sample_rate!=stream->sampleRate || audio->channels!=stream->channelCount ||
            std::uint64_t(audio->time_base.numerator)*stream->timeBase.denominator!=
            std::uint64_t(audio->time_base.denominator)*stream->timeBase.numerator)
            throw Failure("Decoded audio does not match the declared stream format");
        Decoded value;value.audio=std::move(*audio);value.starts.reserve(value.audio.chunks.size());value.ends.reserve(value.audio.chunks.size());
        const long double base=static_cast<long double>(value.audio.time_base.numerator)/value.audio.time_base.denominator;
        for (const auto& block:value.audio.chunks) {
            if (block.samples.empty() || block.samples.size()%value.audio.channels ||
                block.samples.size()>(policy.maximum_audio_decoded_bytes-context.decoded_bytes)/sizeof(float))
                throw Failure("Decoded audio exceeds the supplied byte budget");
            context.decoded_bytes+=block.samples.size()*sizeof(float);
            long double start=static_cast<long double>(block.pts)*base;
            if (!std::isfinite(start)) throw Failure("Decoded audio timestamp is invalid");
            if (!value.ends.empty()) {
                const auto delta=start-value.ends.back();
                const auto tolerance=base/2+std::numeric_limits<long double>::epsilon()*std::max(1.L,std::abs(start))*8;
                if (std::abs(delta)<=tolerance) start=value.ends.back();
                else if (delta<0) throw Failure("Decoded audio timestamps overlap");
            }
            const auto end=start+static_cast<long double>(block.samples.size()/value.audio.channels)/value.audio.sample_rate;
            if (!(end>start)) throw Failure("Decoded audio timestamp precision is insufficient");
            value.starts.push_back(start);value.ends.push_back(end);
        }
        found=context.decoded.emplace(key,std::move(value)).first;
    }
    const AudioSource result{stream,&found->second};
    context.sources.emplace(&reference,result);
    return result;
}

// Reference objects belong to the immutable project for the entire call, so
// a cached lookup remains valid without another scan for every audio sample.
const TimelineSequence& nested_audio_source(AudioContext& context,const TimelineSequenceReference& reference) {
    if (const auto existing=context.sequences.find(&reference);existing!=context.sequences.end()) return *existing->second;
    charge(context,context.project.sequences.size());
    const auto* child=findTimelineSequence(context.project,reference.sequenceId);
    if (!child || reference.kind!=TimelineStreamKind::Audio || !child->timeBase.numerator ||
        !child->timeBase.denominator || !child->audioSampleRate)
        throw Failure("The nested audio sequence is unavailable");
    context.sequences.emplace(&reference,child);
    return *child;
}

// The same clip contract applies at every nesting level. A zero or unsupported
// time map cannot be approximated without changing the authored result.
std::uint64_t audio_clip_rate(const TimelineClipProperties& properties,const TimelineAudioMix& settings) {
    const auto rate=properties.playbackRate.numerator<0 ?
        std::uint64_t(-(properties.playbackRate.numerator+1))+1 : std::uint64_t(properties.playbackRate.numerator);
    if (active(properties.effects) || !properties.timeMap.empty() ||
        properties.audioStretchMode!=TimelineAudioStretchMode::Resample || !rate ||
        !properties.playbackRate.denominator ||
        (properties.preservePitch && rate!=properties.playbackRate.denominator) ||
        !settings.channelMatrix.empty() || !settings.outputBusId.empty() || !std::isfinite(settings.gainDb) ||
        !std::isfinite(settings.pan) || settings.pan < -1 || settings.pan > 1 ||
        settings.fadeInTicks<0 || settings.fadeOutTicks<0)
        throw Failure("The audio clip requires an unsupported effect, stretch, time map or channel map");
    return rate;
}

// Map a position in the clip's original content domain to source seconds.
// Reverse playback starts on the final source sample of its half-open trim.
long double audio_source_seconds(const TimelineClipProperties& properties,long double offset,
                                 long double tick_seconds,long double source_base,
                                 std::uint64_t rate,std::uint32_t source_rate) {
    const long double start=static_cast<long double>(properties.sourceRange.start)*source_base;
    const long double duration=static_cast<long double>(properties.sourceRange.duration)*source_base;
    const long double travelled=offset*tick_seconds*static_cast<long double>(rate)/properties.playbackRate.denominator;
    bool reverse=properties.playbackRate.numerator<0;
    long double distance=travelled;
    if (properties.loopMode!=TimelineLoopMode::None) {
        if (!std::isfinite(duration) || duration<=0) throw Failure("Invalid looping audio trim");
        const auto cycle=std::floor(distance/duration);
        if (!std::isfinite(cycle) || std::abs(cycle)>9007199254740992.L)
            throw Failure("The looping audio phase exceeds its precision budget");
        distance-=cycle*duration;
        if (properties.loopMode==TimelineLoopMode::PingPong && std::fmod(std::abs(cycle),2.L)>=1.L) reverse=!reverse;
    }
    const long double seconds=reverse ? start+duration-distance-1.L/source_rate : start+distance;
    if (!std::isfinite(seconds)) throw Failure("Audio source time is not representable");
    return seconds;
}

using AudioPair=std::array<double,2>;
AudioPair sequence_audio_at(AudioContext&,const TimelineSequence&,long double,std::size_t);

// The child is mixed on its own sample grid before resampling into the parent.
// No full child buffer is allocated; repeated traversal is explicitly charged.
AudioPair sample_nested_audio(AudioContext& context,const TimelineSequence& child,long double seconds,std::size_t depth) {
    if (depth>=64 || !child.timeBase.numerator || !child.timeBase.denominator || child.durationTicks<=0 ||
        child.audioSampleRate<8000 || child.audioSampleRate>192000 ||
        (child.audioChannelLayout!="mono" && child.audioChannelLayout!="stereo"))
        throw Failure("The nested sequence audio format or depth is unsupported");
    const long double tick=static_cast<long double>(child.timeBase.numerator)/child.timeBase.denominator;
    const long double start=static_cast<long double>(child.startTicks)*tick;
    const long double length=static_cast<long double>(child.durationTicks)*tick;
    long double position=(seconds-start)*child.audioSampleRate;
    const long double count=std::ceil(length*child.audioSampleRate);
    const long double step=1.L/(child.audioSampleRate*tick);
    // Different desktop floating-point formats can round a mathematically
    // integral sample by a few ulps, especially after reverse mapping.
    const auto tolerance=std::numeric_limits<long double>::epsilon()*16*
        std::max({1.L,std::abs(start*child.audioSampleRate),std::abs(position)});
    if (position<0 && position>=-tolerance) position=0;
    const auto nearest=std::round(position);
    if (nearest>=0 && nearest<count && std::abs(position-nearest)<=tolerance) position=nearest;
    if (!std::isfinite(position) || !std::isfinite(count) || position<0 || seconds>=start+length ||
        count<1 || count>9007199254740992.L || position>=count ||
        static_cast<long double>(child.startTicks)+step==static_cast<long double>(child.startTicks))
        throw Failure("The nested sequence audio position exceeds its precision or source range");
    const auto lower=std::floor(position);
    const auto first=sequence_audio_at(context,child,static_cast<long double>(child.startTicks)+lower*step,depth+1);
    const auto fraction=double(position-lower);
    if (fraction<=std::numeric_limits<double>::epsilon()*8 || lower+1>=count) return first;
    const auto second=sequence_audio_at(context,child,static_cast<long double>(child.startTicks)+(lower+1)*step,depth+1);
    return {first[0]+(second[0]-first[0])*fraction,first[1]+(second[1]-first[1])*fraction};
}

// Evaluate one child output sample from the same clip, transition, solo, fade
// and channel rules as the outer mix. Borrowed tracks stay unchanged. The
// return is always a pair; a mono child duplicates its one mixed channel.
AudioPair sequence_audio_at(AudioContext& context,const TimelineSequence& sequence,long double at,std::size_t depth) {
    charge(context);
    bool solo=false;
    for (const auto& item:sequence.tracks) {
        charge(context);
        if (const auto* track=std::get_if<TimelineAudioTrack>(&item))
            solo=solo || (track->properties.enabled && track->properties.solo);
    }
    const long double tick=static_cast<long double>(sequence.timeBase.numerator)/sequence.timeBase.denominator;
    AudioPair mixed{};
    for (const auto& item:sequence.tracks) {
        charge(context);
        const auto* track=std::get_if<TimelineAudioTrack>(&item);
        if (!track || !track->properties.enabled || track->properties.muted || (solo && !track->properties.solo)) continue;
        if (active(track->properties.effects) || !track->properties.outputBusId.empty() || track->properties.effectTimeMap)
            throw Failure("The audio track requires an unsupported effect or output bus");
        for (const auto& transition:track->transitions) {
            charge(context);
            if (transition.enabled && inside(at,transition.timelineRange) &&
                (transition.typeId!="builtin.equal-power-fade" || !transition.parameters.empty() || !transition.automation.empty()))
                throw Failure("The audio track contains an unsupported transition");
        }
        for (const auto& clip:track->clips) {
            charge(context);
            const auto& properties=clip.properties;const auto& settings=clip.mix;
            if (!properties.enabled) continue;
            double weight=inside(at,properties.timelineRange) ? 1. : 0.;
            for (const auto& transition:track->transitions) {
                charge(context);
                if (!transition.enabled || !inside(at,transition.timelineRange)) continue;
                // Project validation has already resolved both endpoint IDs.
                if (transition.fromClipId!=properties.id && transition.toClipId!=properties.id) continue;
                const auto phase=std::clamp(double((at-transition.timelineRange.start)/transition.timelineRange.duration),0.,1.);
                weight=transition.fromClipId==properties.id ? std::cos(phase*std::numbers::pi/2)
                                                          : std::sin(phase*std::numbers::pi/2);
                break;
            }
            if (!weight) continue;
            const auto rate=audio_clip_rate(properties,settings);
            const auto offset=at-properties.timelineRange.start+(properties.contentWindow ? properties.contentWindow->offsetTicks : 0);
            const auto content_duration=properties.contentWindow ? properties.contentWindow->durationTicks : properties.timelineRange.duration;
            if (settings.fadeInTicks) weight*=std::clamp(double(offset/settings.fadeInTicks),0.,1.);
            if (settings.fadeOutTicks) weight*=std::clamp(double((content_duration-offset)/settings.fadeOutTicks),0.,1.);
            if (!weight) continue;
            AudioPair source{};
            if (const auto* reference=std::get_if<TimelineMediaReference>(&properties.source)) {
                const auto input=audio_source(context,*reference);
                const long double base=static_cast<long double>(input.stream->timeBase.numerator)/input.stream->timeBase.denominator;
                const auto seconds=audio_source_seconds(properties,offset,tick,base,rate,input.decoded->audio.sample_rate);
                source[0]=sample(*input.decoded,seconds,0);
                source[1]=input.stream->channelCount==2 ? sample(*input.decoded,seconds,1) : source[0];
            } else if (const auto* reference=std::get_if<TimelineSequenceReference>(&properties.source)) {
                const auto& child=nested_audio_source(context,*reference);
                const long double base=static_cast<long double>(child.timeBase.numerator)/child.timeBase.denominator;
                const auto seconds=audio_source_seconds(properties,offset,tick,base,rate,child.audioSampleRate);
                source=sample_nested_audio(context,child,seconds,depth);
            } else throw Failure("Generated audio clips require a sequence audio generator");
            const auto gain=std::pow(10.,settings.gainDb/20.)*(settings.phaseInverted ? -1. : 1.);
            if (!std::isfinite(gain)) throw Failure("Audio gain is not representable");
            const auto left=source[0]*std::min(1.,1.-settings.pan);
            const auto right=source[1]*std::min(1.,1.+settings.pan);
            if (sequence.audioChannelLayout=="mono") {
                const auto value=gain*weight*(left+right)*.5;mixed[0]+=value;mixed[1]+=value;
            } else {mixed[0]+=gain*weight*left;mixed[1]+=gain*weight*right;}
            if (!std::isfinite(mixed[0]) || !std::isfinite(mixed[1])) throw Failure("The nested audio mix is not representable");
        }
    }
    return mixed;
}
}
#endif

std::expected<SequenceAudio,std::string> render_sequence_audio(const SequenceAudioRequest& request) {
#if !CONGREGATION_VIDEO_IMPORT
    (void)request;
    return std::unexpected("Audio decoding is unavailable in this build");
#else
    using namespace iiSharedCanvas;
    try {
        const auto& policy=request.policy;
        if (!request.document.sequenceProject || !policy.maximum_items || !policy.maximum_audio_frames ||
            !policy.maximum_audio_decoded_bytes || !policy.maximum_audio_mix_values || !policy.maximum_audio_work ||
            !policy.maximum_audio_packets || !policy.maximum_input_bytes || !policy.maximum_media_bytes)
            throw Failure("Invalid sequence audio work budget");
        const auto& project=*request.document.sequenceProject;
        auto checked=project_sequence({project,request.sequence_id,{},false,policy.maximum_items});
        if (!checked) throw Failure(checked.error());
        const auto* sequence=findTimelineSequence(project,request.sequence_id);
        if (!sequence || !sequence->timeBase.numerator || !sequence->timeBase.denominator ||
            sequence->audioSampleRate<8000 || sequence->audioSampleRate>192000 ||
            (sequence->audioChannelLayout!="mono" && sequence->audioChannelLayout!="stereo") ||
            request.range.duration<=0 || request.range.start<sequence->startTicks ||
            request.range.start>std::numeric_limits<std::int64_t>::max()-request.range.duration ||
            sequence->startTicks>std::numeric_limits<std::int64_t>::max()-sequence->durationTicks ||
            request.range.start+request.range.duration>sequence->startTicks+sequence->durationTicks)
            throw Failure("Invalid sequence audio format or work area");
        const auto channels=sequence->audioChannelLayout=="mono" ? 1u : 2u;
        const long double tick_seconds=static_cast<long double>(sequence->timeBase.numerator)/sequence->timeBase.denominator;
        const long double tick_step=1.L/(sequence->audioSampleRate*tick_seconds);
        const long double exact_frames=static_cast<long double>(request.range.duration)*tick_seconds*sequence->audioSampleRate;
        if (!std::isfinite(exact_frames) || exact_frames<=0 || exact_frames>policy.maximum_audio_frames ||
            static_cast<long double>(request.range.start)+tick_step==static_cast<long double>(request.range.start))
            throw Failure("The sequence work area exceeds the audio frame or precision budget");
        const auto frames=std::size_t(std::ceil(exact_frames));
        if (!frames || frames>policy.maximum_audio_frames || frames>policy.maximum_audio_mix_values/channels)
            throw Failure("The sequence work area exceeds the audio mix budget");
        iiAudioProcessing::MixRequest mix;mix.frames=frames;mix.channels=channels;
        std::size_t mix_values=frames*channels;
        AudioContext context{request,project};
        const bool solo=std::ranges::any_of(sequence->tracks,[](const auto& track) {
            const auto* audio=std::get_if<TimelineAudioTrack>(&track);
            return audio && audio->properties.enabled && audio->properties.solo;
        });
        for (const auto& track_variant:sequence->tracks) {
            if (request.cancelled && request.cancelled()) throw Failure("Sequence audio rendering was cancelled");
            const auto* track=std::get_if<TimelineAudioTrack>(&track_variant);
            if (!track || !track->properties.enabled || track->properties.muted || (solo && !track->properties.solo)) continue;
            if (active(track->properties.effects) || !track->properties.outputBusId.empty() || track->properties.effectTimeMap)
                throw Failure("The audio track requires an unsupported effect or output bus");
            for (const auto& transition:track->transitions) if (transition.enabled &&
                static_cast<long double>(transition.timelineRange.start)<static_cast<long double>(request.range.start)+request.range.duration &&
                static_cast<long double>(transition.timelineRange.start)+transition.timelineRange.duration>request.range.start &&
                (transition.typeId!="builtin.equal-power-fade" || !transition.parameters.empty() || !transition.automation.empty()))
                throw Failure("The audio track contains an unsupported transition");
            for (const auto& clip:track->clips) {
                const auto& p=clip.properties;const auto& settings=clip.mix;
                if (!p.enabled) continue;
                // Ignore clips that cannot contribute to this work area before
                // opening their sources or validating unrelated effects.
                long double begin=p.timelineRange.start,end=begin+p.timelineRange.duration;
                for (const auto& transition:track->transitions) if (transition.enabled &&
                    (transition.fromClipId==p.id || transition.toClipId==p.id)) {
                    begin=std::min(begin,static_cast<long double>(transition.timelineRange.start));
                    end=std::max(end,static_cast<long double>(transition.timelineRange.start)+transition.timelineRange.duration);
                }
                const auto first_value=std::max(0.L,std::ceil((begin-request.range.start)/tick_step));
                const auto end_value=std::min(static_cast<long double>(frames),std::ceil((end-request.range.start)/tick_step));
                if (!(end_value>first_value)) continue;
                const auto first=std::size_t(first_value),count=std::size_t(end_value-first_value);
                const auto rate_magnitude=audio_clip_rate(p,settings);
                const auto* reference=std::get_if<TimelineMediaReference>(&p.source);
                const auto* nested_reference=std::get_if<TimelineSequenceReference>(&p.source);
                AudioSource input{nullptr,nullptr};
                const TimelineSequence* child=nullptr;
                long double source_base=0;
                std::uint32_t source_rate=0;
                if (reference) {
                    input=audio_source(context,*reference);
                    source_base=static_cast<long double>(input.stream->timeBase.numerator)/input.stream->timeBase.denominator;
                    source_rate=input.decoded->audio.sample_rate;
                } else if (nested_reference) {
                    child=&nested_audio_source(context,*nested_reference);
                    source_base=static_cast<long double>(child->timeBase.numerator)/child->timeBase.denominator;
                    source_rate=child->audioSampleRate;
                } else throw Failure("Generated audio clips require a sequence audio generator");
                if (count>(policy.maximum_audio_mix_values-mix_values)/channels ||
                    track->transitions.size()+1>policy.maximum_audio_work ||
                    count>(policy.maximum_audio_work-context.work)/(track->transitions.size()+1))
                    throw Failure("Sequence audio mixing exceeds the supplied work budget");
                mix_values+=count*channels;context.work+=count*(track->transitions.size()+1);
                iiAudioProcessing::Clip output;output.start_frame=std::int64_t(first);output.samples.resize(count*channels);
                const auto gain=std::pow(10.,settings.gainDb/20.)*(settings.phaseInverted ? -1. : 1.);
                if (!std::isfinite(gain)) throw Failure("Audio gain is not representable");
                for (std::size_t i=0;i<count;++i) {
                    if ((i&4095U)==0 && request.cancelled && request.cancelled()) throw Failure("Sequence audio rendering was cancelled");
                    const long double at=static_cast<long double>(request.range.start)+(first+i)*tick_step;
                    double weight=inside(at,p.timelineRange) ? 1. : 0.;
                    for (const auto& transition:track->transitions) if (transition.enabled && inside(at,transition.timelineRange)) {
                        if (transition.fromClipId!=p.id && transition.toClipId!=p.id) continue;
                        const auto phase=std::clamp(double((at-transition.timelineRange.start)/transition.timelineRange.duration),0.,1.);
                        weight=transition.fromClipId==p.id ? std::cos(phase*std::numbers::pi/2) : std::sin(phase*std::numbers::pi/2);
                        break;
                    }
                    if (!weight) continue;
                    const long double offset=at-p.timelineRange.start+(p.contentWindow ? p.contentWindow->offsetTicks : 0);
                    const auto source_seconds=audio_source_seconds(p,offset,tick_seconds,source_base,rate_magnitude,source_rate);
                    const auto content_duration=p.contentWindow ? p.contentWindow->durationTicks : p.timelineRange.duration;
                    if (settings.fadeInTicks) weight*=std::clamp(double(offset/settings.fadeInTicks),0.,1.);
                    if (settings.fadeOutTicks) weight*=std::clamp(double((content_duration-offset)/settings.fadeOutTicks),0.,1.);
                    if (!weight) continue;
                    const auto values=child ? sample_nested_audio(context,*child,source_seconds,0)
                        : AudioPair{sample(*input.decoded,source_seconds,0),
                            input.stream->channelCount==2 ? sample(*input.decoded,source_seconds,1)
                                                          : sample(*input.decoded,source_seconds,0)};
                    const auto left=values[0],right=values[1];
                    const auto pan_left=std::min(1.,1.-settings.pan),pan_right=std::min(1.,1.+settings.pan);
                    if (channels==1) output.samples[i]=gain*weight*(left*pan_left+right*pan_right)*.5;
                    else {
                        output.samples[i*2]=gain*weight*left*pan_left;
                        output.samples[i*2+1]=gain*weight*right*pan_right;
                    }
                }
                mix.clips.push_back(std::move(output));
            }
        }
        if (request.cancelled && request.cancelled()) throw Failure("Sequence audio rendering was cancelled");
        auto mixed=iiAudioProcessing::mix(mix);
        SequenceAudio result{request.range,sequence->audioSampleRate,channels,{}};result.samples.reserve(mixed.samples.size());
        for (const auto value:mixed.samples) {
            if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                throw Failure("The audio mix is not representable as float PCM");
            result.samples.push_back(float(value));
        }
        return result;
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot render sequence audio: ")+error.what());
    } catch (...) {return std::unexpected("Cannot render sequence audio");}
#endif
}
} // namespace congregation::native

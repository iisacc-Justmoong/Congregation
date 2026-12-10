#include "SequenceRenderPolicy.h"
#include <Canvas/CanvasDefinition.h>
#include <iiGUI/Image.h>
#include <iiJson/Json.h>
#include <limits>
#include <new>
#include <optional>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
std::optional<std::uint64_t> whole(const Value& value) noexcept {
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::int64_t>(&value.storage());p && *p>=0) return std::uint64_t(*p);
    return std::nullopt;
}
}
std::expected<SequenceRenderPolicy,std::string_view> parse_sequence_render_policy(std::string_view bytes) {
    constexpr std::size_t max_input=64*1024;
    if (bytes.empty() || bytes.size()>max_input) return std::unexpected("Invalid sequence render policy size");
    try {
        auto parsed=ii::json::parse(bytes,{.input_bytes=max_input,.output_bytes=max_input});
        if (!parsed) return std::unexpected("Invalid sequence render policy JSON");
        const auto object=parsed->get<Value::Object>();
        if (!object || (object->get().size()!=25 && object->get().size()!=29))
            return std::unexpected("Unsupported sequence render policy schema");
        const auto version=parsed->find("version"),order=parsed->find("track_order"),crop=parsed->find("crop_units"),
            skew=parsed->find("skew_units"),items=parsed->find("maximum_items"),matches=parsed->find("maximum_matches"),
            media=parsed->find("maximum_media_bytes"),input=parsed->find("maximum_input_bytes"),
            frame=parsed->find("maximum_frame_pixels"),total=parsed->find("maximum_total_pixels"),
            output=parsed->find("maximum_output_pixels"),video_frames=parsed->find("maximum_video_frames"),
            video_bytes=parsed->find("maximum_video_decoded_bytes"),packets=parsed->find("maximum_video_packets"),
            batch_frames=parsed->find("maximum_render_batch_frames"),cache_bytes=parsed->find("maximum_cached_bytes"),
            video_transition=parsed->find("default_video_transition_frames"),audio_transition=parsed->find("default_audio_transition_milliseconds"),
            audio_frames=parsed->find("maximum_audio_frames"),audio_bytes=parsed->find("maximum_audio_decoded_bytes"),
            audio_values=parsed->find("maximum_audio_mix_values"),audio_work=parsed->find("maximum_audio_work"),
            audio_packets=parsed->find("maximum_audio_packets"),audio_buffer=parsed->find("audio_playback_buffer_frames"),
            audio_queued=parsed->find("audio_playback_queued_frames"),
            flow_search=parsed->find("optical_flow_search_radius"),flow_patch=parsed->find("optical_flow_patch_radius"),
            flow_strip=parsed->find("optical_flow_strip_rows"),flow_work=parsed->find("optical_flow_maximum_comparisons");
        if (!version || !order || !crop || !skew || !items || !matches || !media || !input || !frame || !total ||
            !output || !video_frames || !video_bytes || !packets || !batch_frames || !cache_bytes || !video_transition || !audio_transition ||
            !audio_frames || !audio_bytes || !audio_values || !audio_work || !audio_packets || !audio_buffer || !audio_queued || whole(version->get())!=1)
            return std::unexpected("Incomplete sequence render policy");
        const auto ordering=order->get().get<std::string>(),crop_mode=crop->get().get<std::string>(),
            skew_mode=skew->get().get<std::string>();
        const auto nitems=whole(items->get()),nmatches=whole(matches->get()),nmedia=whole(media->get()),
            ninput=whole(input->get()),nframe=whole(frame->get()),ntotal=whole(total->get()),
            noutput=whole(output->get()),nvframes=whole(video_frames->get()),nvbytes=whole(video_bytes->get()),
            npackets=whole(packets->get()),nbatch=whole(batch_frames->get()),ncache=whole(cache_bytes->get()),
            nvideo_transition=whole(video_transition->get()),naudio_transition=whole(audio_transition->get()),
            naframes=whole(audio_frames->get()),nabytes=whole(audio_bytes->get()),navalues=whole(audio_values->get()),
            nawork=whole(audio_work->get()),napackets=whole(audio_packets->get()),
            nabuffer=whole(audio_buffer->get()),naqueued=whole(audio_queued->get());
        const auto limits=iiSharedCanvas::SerializationLimits{};
        constexpr auto size_limit=std::numeric_limits<std::size_t>::max();
        if (!ordering || !crop_mode || !skew_mode || !nitems || !nmatches || !nmedia || !ninput || !nframe || !ntotal ||
            !noutput || !nvframes || !nvbytes || !npackets || !nbatch || !ncache || !nvideo_transition || !naudio_transition ||
            !naframes || !nabytes || !navalues || !nawork || !napackets || !nabuffer || !naqueued ||
            !*naframes || !*nabytes || !*navalues || !*nawork || !*napackets || !*nabuffer ||
            *nabuffer>8192 || *naqueued<*nabuffer || *naqueued>65536 ||
            *nabytes>limits.maximumTimelineMediaBytes || *napackets>limits.maximumTotalMotionKeyframes ||
            *naframes>size_limit || *nabytes>size_limit || *navalues>size_limit || *nawork>size_limit || *napackets>size_limit ||
            !*nvideo_transition || *nvideo_transition>100000 || !*naudio_transition || *naudio_transition>600000 ||
            !*nbatch || *nbatch>limits.maximumTotalVideoFrames || !*ncache || !*nitems || *nitems>limits.maximumTotalMotionKeyframes ||
            !*nmatches || *nmatches>*nitems || !*nmedia || *nmedia>limits.maximumTimelineMediaBytes ||
            !*ninput || *ninput>*nmedia || !*nframe || *nframe>ii::gui::maximum_image_pixels ||
            !*ntotal || *ntotal>CanvasMaximumPixels || *nframe>*ntotal || !*noutput ||
            *noutput>ii::gui::maximum_image_pixels || *noutput>*ntotal || !*nvframes ||
            *nvframes>limits.maximumTotalVideoFrames || !*nvbytes || *nvbytes>limits.maximumTimelineMediaBytes ||
            !*npackets || *npackets>limits.maximumTotalMotionKeyframes ||
            *nitems>size_limit || *nmatches>size_limit || *nmedia>size_limit || *ninput>size_limit || *nframe>size_limit ||
            *ntotal>size_limit || *noutput>size_limit || *nvframes>size_limit || *nvbytes>size_limit ||
            *npackets>size_limit || *nbatch>size_limit)
            return std::unexpected("Invalid sequence render work limits");
        if ((ordering->get()!="first_is_bottom" && ordering->get()!="first_is_top") ||
            (crop_mode->get()!="pixels" && crop_mode->get()!="percent") ||
            (skew_mode->get()!="factor" && skew_mode->get()!="degrees"))
            return std::unexpected("Unsupported sequence render units or track order");
        std::optional<SequenceOpticalFlowPolicy> optical_flow;
        const auto flow_fields=std::size_t(bool(flow_search))+std::size_t(bool(flow_patch))+
                               std::size_t(bool(flow_strip))+std::size_t(bool(flow_work));
        if ((flow_fields!=0 && flow_fields!=4) || object->get().size()!=25+flow_fields)
            return std::unexpected("Incomplete sequence optical-flow policy");
        if (flow_fields) {
            const auto search=whole(flow_search->get()),patch=whole(flow_patch->get()),
                strip=whole(flow_strip->get()),work=whole(flow_work->get());
            if (!search || !patch || !strip || !work || *search>64 || *patch>16 || !*strip ||
                *strip>std::numeric_limits<std::uint32_t>::max() || !*work)
                return std::unexpected("Invalid sequence optical-flow policy");
            optical_flow=SequenceOpticalFlowPolicy{std::uint32_t(*search),std::uint32_t(*patch),
                                                   std::uint32_t(*strip),*work};
        }
        return SequenceRenderPolicy{ordering->get()=="first_is_bottom" ? SequenceTrackOrder::first_is_bottom : SequenceTrackOrder::first_is_top,
            crop_mode->get()=="pixels" ? SequenceCropUnits::pixels : SequenceCropUnits::percent,
            skew_mode->get()=="factor" ? SequenceSkewUnits::factor : SequenceSkewUnits::degrees,
            std::size_t(*nitems),std::size_t(*nmatches),std::size_t(*nmedia),std::size_t(*ninput),std::size_t(*nframe),
            std::size_t(*ntotal),std::size_t(*noutput),std::size_t(*nvframes),std::size_t(*nvbytes),std::size_t(*npackets),
            std::size_t(*nbatch),*ncache,std::uint32_t(*nvideo_transition),std::uint32_t(*naudio_transition),
            std::size_t(*naframes),std::size_t(*nabytes),std::size_t(*navalues),std::size_t(*nawork),std::size_t(*napackets),
            std::uint32_t(*nabuffer),std::uint32_t(*naqueued),std::move(optical_flow)};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to parse sequence render policy");
    } catch (...) {
        return std::unexpected("Cannot parse sequence render policy");
    }
}
} // namespace congregation::native

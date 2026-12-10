#include "SequenceFrameDecode.h"
#include <iiVisualCodec/ImageCodec.h>
#if CONGREGATION_VIDEO_IMPORT
#include <iiVisualCodec/VideoCodec.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <stdexcept>
#include <utility>

namespace congregation::native {
namespace {
// APNG contains multiple source frames; the still-image decoder must not
// silently substitute its first frame for the requested sequence sample.
bool static_png(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size()<8) return false;
    std::size_t position=8;
    while (position<=bytes.size() && bytes.size()-position>=12) {
        const std::uint64_t size=(std::uint64_t(bytes[position])<<24)|(std::uint64_t(bytes[position+1])<<16)|
            (std::uint64_t(bytes[position+2])<<8)|bytes[position+3];
        if (size>bytes.size()-position-12) return false;
        const auto* type=bytes.data()+position+4;
        if (type[0]=='a' && type[1]=='c' && type[2]=='T' && type[3]=='L') return false;
        position+=std::size_t(size)+12;
        if (type[0]=='I' && type[1]=='E' && type[2]=='N' && type[3]=='D') return position==bytes.size();
    }
    return false;
}
#if CONGREGATION_VIDEO_IMPORT
// Reject arbitrary perspective or reflection matrices; canonical rotations
// are normalized to upright output without changing source pixels.
std::optional<unsigned> video_quarter_turns(const ii::visual::video::DisplayInfo& info) noexcept {
    constexpr std::array<std::int32_t,9> identity{65536,0,0,0,65536,0,0,0,1073741824};
    constexpr std::array<std::int32_t,9> left{0,-65536,0,65536,0,0,0,0,1073741824};
    constexpr std::array<std::int32_t,9> upside_down{-65536,0,0,0,-65536,0,0,0,1073741824};
    constexpr std::array<std::int32_t,9> right{0,65536,0,-65536,0,0,0,0,1073741824};
    if (!info.has_display_matrix || info.display_matrix==identity) return 0;
    if (info.display_matrix==left) return 1;
    if (info.display_matrix==upside_down) return 2;
    if (info.display_matrix==right) return 3;
    return std::nullopt;
}
struct DecodedVideo final {
    ii::visual::video::TimedVideo value;
    unsigned turns=0;
};
#endif
}
std::expected<std::vector<std::shared_ptr<const RasterLayer>>,std::string>
decode_sequence_frames(const SequenceDecodeRequest& request) {
    namespace visual=ii::visual::image;
    if (!request.maximum_input_bytes || !request.maximum_frame_pixels || !request.maximum_total_pixels ||
        request.maximum_frame_pixels>std::numeric_limits<std::size_t>::max()/4)
        return std::unexpected("Invalid sequence decode budget");
    try {
        std::vector<std::shared_ptr<const RasterLayer>> result;result.reserve(request.plan.sources.size());
        std::map<std::pair<std::string,std::uint64_t>,std::shared_ptr<const RasterLayer>> cache;
        std::size_t total_pixels=0;
#if CONGREGATION_VIDEO_IMPORT
        std::map<std::string,DecodedVideo> video_cache;
        std::size_t total_video_bytes=0,total_video_frames=0;
#endif
        for (const auto& source:request.plan.sources) {
            if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame decoding was cancelled");
            if (!source.bytes || source.bytes->empty() || source.bytes->size()>request.maximum_input_bytes)
                return std::unexpected("Sequence media is missing or exceeds the decode input budget");
            const bool still=source.media_type=="image/png" || source.media_type=="image/jpeg" || source.media_type=="image/bmp";
            const auto key=std::pair{source.owned_media_id,still ? std::uint64_t{0} : source.match.sourceFrameIndex};
            if (const auto found=cache.find(key);found!=cache.end()) {result.push_back(found->second);continue;}
            RasterLayer pixels;
            if (source.media_type=="application/vnd.iisacc.argb32-sequence") {
                auto decoded=iiSharedCanvas::RawSequenceFrameReader{}(*source.bytes,source.match.sourceFrameIndex,
                                                                      request.maximum_frame_pixels);
                if (!decoded.ok()) return std::unexpected(decoded.error);
                pixels=std::move(decoded.pixels);
            }
#if CONGREGATION_VIDEO_IMPORT
            else if (source.media_type.starts_with("video/")) {
                namespace video=ii::visual::video;
                const auto& stream=source.stream;
                if (!request.maximum_video_frames || !request.maximum_video_decoded_bytes || !request.maximum_video_packets ||
                    stream.pixelAspectRatio.numerator<=0 || stream.pixelAspectRatio.denominator==0 ||
                    std::uint64_t(stream.pixelAspectRatio.numerator)!=stream.pixelAspectRatio.denominator ||
                    stream.mirroredHorizontal || stream.mirroredVertical ||
                    (!stream.color.primaries.empty() && stream.color.primaries!="bt709" && stream.color.primaries!="srgb") ||
                    (!stream.color.transfer.empty() && stream.color.transfer!="srgb" && stream.color.transfer!="iec61966-2-1"))
                    return std::unexpected("The sequence video requires unsupported display or color normalization");
                auto found=video_cache.find(source.owned_media_id);
                if (found==video_cache.end()) {
                    if (total_video_bytes>=request.maximum_video_decoded_bytes || total_video_frames>=request.maximum_video_frames)
                        return std::unexpected("Sequence video exceeds the decoded byte budget");
                    video::Limits limits;limits.input_bytes=request.maximum_input_bytes;
                    limits.decoded_bytes=request.maximum_video_decoded_bytes-total_video_bytes;
                    limits.image.pixel_bytes=request.maximum_frame_pixels*4;
                    limits.frames=request.maximum_video_frames-total_video_frames;limits.packets=request.maximum_video_packets;
                    const auto inventory=video::inspect_streams(*source.bytes,limits);
                    const auto display=video::inspect_display(*source.bytes,limits);
                    if (!inventory || inventory->video!=1 || !display) return std::unexpected("The sequence video stream is ambiguous");
                    const auto turns=video_quarter_turns(*display);const auto aspect=display->sample_aspect_ratio;
                    if (!turns || (aspect.numerator!=0 && (aspect.numerator<=0 || aspect.denominator<=0 ||
                        aspect.numerator!=aspect.denominator)) || (!display->rotation_tag.empty() && display->rotation_tag!="0") ||
                        display->video.spatial.projection!=ii::visual::spatial::Projection::rectilinear ||
                        display->video.spatial.stereo!=ii::visual::spatial::StereoLayout::mono)
                        return std::unexpected("The sequence video display transform is unsupported");
                    auto decoded=video::decode_with_timing(*source.bytes,limits,request.cancelled);
                    if (!decoded) return std::unexpected(decoded.error().message);
                    if (decoded->used_fallback_timestamps || decoded->frame_display_matrix_differs || decoded->video.frames.empty())
                        return std::unexpected("The sequence video has ambiguous timestamps or per-frame display transforms");
                    std::size_t decoded_bytes=0;
                    for (const auto& frame:decoded->video.frames) {
                        if (frame.image.rgba.size()>limits.decoded_bytes-decoded_bytes)
                            return std::unexpected("Sequence video exceeds the decoded byte budget");
                        decoded_bytes+=frame.image.rgba.size();
                    }
                    total_video_bytes+=decoded_bytes;
                    total_video_frames+=decoded->video.frames.size();
                    found=video_cache.emplace(source.owned_media_id,DecodedVideo{std::move(*decoded),*turns}).first;
                }
                const auto& decoded=found->second.value.video;
                if (source.match.sourceFrameIndex>=decoded.frames.size() || decoded.info.time_base.numerator<=0 ||
                    decoded.info.time_base.denominator<=0 || !stream.timeBase.numerator || !stream.timeBase.denominator ||
                    std::uint64_t(decoded.info.time_base.numerator)*stream.timeBase.denominator!=
                    std::uint64_t(decoded.info.time_base.denominator)*stream.timeBase.numerator)
                    return std::unexpected("The decoded sequence video timing differs from its document metadata");
                const auto index=std::size_t(source.match.sourceFrameIndex);
                const auto& frame=decoded.frames[index];
                if (!stream.timing.samples.empty()) {
                    if (index>=stream.timing.samples.size() || frame.pts!=stream.timing.samples[index].presentationTicks)
                        return std::unexpected("The decoded sequence frame timestamp does not match its media index");
                } else {
                    if (!stream.timing.nominal || !stream.timing.nominal->numerator || !stream.timing.nominal->denominator ||
                        source.match.sourceFrameIndex>(1ULL<<40))
                        return std::unexpected("The sequence video lacks precise source-frame timing");
                    const long double ticks=static_cast<long double>(stream.startTicks)+
                        static_cast<long double>(source.match.sourceFrameIndex)*stream.timing.nominal->denominator*
                        stream.timeBase.denominator/(static_cast<long double>(stream.timing.nominal->numerator)*stream.timeBase.numerator);
                    if (!std::isfinite(ticks) || std::abs(static_cast<long double>(frame.pts)-ticks)>.500001L)
                        return std::unexpected("The decoded sequence frame timestamp does not match its nominal rate");
                }
                const auto& image=frame.image;const auto turns=found->second.turns;
                if (!image.width || !image.height || image.width>std::uint32_t(std::numeric_limits<int>::max()) ||
                    image.height>std::uint32_t(std::numeric_limits<int>::max()) ||
                    std::uint64_t(image.width)*image.height>request.maximum_frame_pixels ||
                    image.rgba.size()!=std::uint64_t(image.width)*image.height*4)
                    return std::unexpected("The video decoder returned invalid pixels");
                pixels=makeRasterLayer(int(turns%2 ? image.height : image.width),int(turns%2 ? image.width : image.height));
                for (std::uint32_t y=0;y<image.height;++y) for (std::uint32_t x=0;x<image.width;++x) {
                    const auto* p=image.rgba.data()+(std::size_t(y)*image.width+x)*4;
                    auto dx=x,dy=y;
                    if (turns==1) {dx=y;dy=image.width-1-x;}
                    else if (turns==2) {dx=image.width-1-x;dy=image.height-1-y;}
                    else if (turns==3) {dx=image.height-1-y;dy=x;}
                    pixels.pixels[std::size_t(dy)*std::size_t(pixels.width)+dx]=
                        (std::uint32_t(p[3])<<24)|(std::uint32_t(p[0])<<16)|(std::uint32_t(p[1])<<8)|std::uint32_t(p[2]);
                }
            }
#endif
            else {
                visual::Format expected;
                if (source.media_type=="image/png") expected=visual::Format::png;
                else if (source.media_type=="image/jpeg") expected=visual::Format::jpeg;
                else if (source.media_type=="image/bmp") expected=visual::Format::bmp;
                else return std::unexpected("The sequence media format needs a different decoder");
                visual::Limits limits;limits.input_bytes=request.maximum_input_bytes;
                limits.pixel_bytes=request.maximum_frame_pixels*4;
                const auto info=visual::inspect(*source.bytes,limits);
                if (!info || info->format!=expected || (expected==visual::Format::png && !static_png(*source.bytes)))
                    return std::unexpected("Invalid or animated still-image sequence media");
                auto image=visual::decode(*source.bytes,limits);
                if (!image) return std::unexpected(image.error().message);
                if (!image->metadata.icc_profile.empty()) {
                    image=visual::to_srgb(std::move(*image),limits);
                    if (!image) return std::unexpected(image.error().message);
                }
                if (!image->width || !image->height || image->width>std::uint32_t(std::numeric_limits<int>::max()) ||
                    image->height>std::uint32_t(std::numeric_limits<int>::max()) ||
                    std::uint64_t(image->width)*image->height>request.maximum_frame_pixels ||
                    image->rgba.size()!=std::uint64_t(image->width)*image->height*4)
                    return std::unexpected("The still-image decoder returned invalid pixels");
                pixels=makeRasterLayer(int(image->width),int(image->height));
                for (std::size_t i=0;i<pixels.pixels.size();++i) {
                    const auto* p=image->rgba.data()+4*i;
                    pixels.pixels[i]=(std::uint32_t(p[3])<<24)|(std::uint32_t(p[0])<<16)|
                                     (std::uint32_t(p[1])<<8)|std::uint32_t(p[2]);
                }
            }
            if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame decoding was cancelled");
            if (pixels.width<=0 || pixels.height<=0 ||
                std::uint64_t(pixels.width)*std::uint64_t(pixels.height)!=pixels.pixels.size() ||
                pixels.pixels.size()>request.maximum_frame_pixels ||
                pixels.pixels.size()>request.maximum_total_pixels-total_pixels)
                return std::unexpected("Decoded sequence pixels exceed the supplied budget");
            total_pixels+=pixels.pixels.size();
            auto owned=std::make_shared<const RasterLayer>(std::move(pixels));
            cache.emplace(key,owned);result.push_back(std::move(owned));
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to decode sequence frames");
    } catch (const std::length_error&) {
        return std::unexpected("Decoded sequence frames exceed a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot decode sequence frames: ")+error.what());
    }
}
} // namespace congregation::native

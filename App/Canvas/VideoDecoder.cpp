#include "VideoDecoder.h"

#include <iiVisualCodec/VideoCodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace congregation::native {
namespace {
namespace visual = ii::visual;
using namespace iiSharedCanvas;
// Preserve a decoder failure without returning partial frame data.
DecodedVideoResult failure(MediaIoCode code, std::string message)
{
    return {{}, {code, std::move(message), {}}};
}
// Translate codec errors into the canvas media contract.
DecodedVideoResult failure(const visual::image::Error &error)
{
    using Code = visual::image::ErrorCode;
    switch (error.code) {
    case Code::invalid_input: return failure(MediaIoCode::InvalidData, error.message);
    case Code::unsupported_format: return failure(MediaIoCode::UnsupportedFormat, error.message);
    case Code::limit_exceeded: return failure(MediaIoCode::LimitExceeded, error.message);
    case Code::cancelled: return failure(MediaIoCode::Cancelled, error.message);
    case Code::codec_failure: return failure(MediaIoCode::IoError, error.message);
    }
    return failure(MediaIoCode::IoError, error.message);
}
// Narrow an SDK byte budget without overflowing the host address size.
std::size_t boundedSize(std::uint64_t value)
{
    return static_cast<std::size_t>(std::min<std::uint64_t>(value, std::numeric_limits<std::size_t>::max()));
}
// Compare rational frame rates without introducing floating-point rounding.
bool sameRate(FrameRate a, visual::video::Rational b)
{
    return b.numerator > 0 && b.denominator > 0
        && std::uint64_t(a.numerator) * std::uint64_t(b.denominator)
           == std::uint64_t(a.denominator) * std::uint64_t(b.numerator);
}
// Restrict display transforms to the canonical pixel rotations we can apply.
std::optional<unsigned> quarterTurns(const visual::video::DisplayInfo &info)
{
    constexpr std::array<std::int32_t, 9> identity{65536, 0, 0, 0, 65536, 0, 0, 0, 1073741824};
    constexpr std::array<std::int32_t, 9> left{0, -65536, 0, 65536, 0, 0, 0, 0, 1073741824};
    constexpr std::array<std::int32_t, 9> upsideDown{-65536, 0, 0, 0, -65536, 0, 0, 0, 1073741824};
    constexpr std::array<std::int32_t, 9> right{0, 65536, 0, -65536, 0, 0, 0, 0, 1073741824};
    if (!info.has_display_matrix || info.display_matrix == identity) return 0;
    if (info.display_matrix == left) return 1;
    if (info.display_matrix == upsideDown) return 2;
    if (info.display_matrix == right) return 3;
    return {};
}
// Reject timing that the constant-rate document model cannot preserve.
bool constantTiming(const visual::video::Video &video)
{
    const auto rate = video.info.frame_rate, base = video.info.time_base;
    if (video.frames.empty() || rate.numerator <= 0 || rate.denominator <= 0
        || base.numerator <= 0 || base.denominator <= 0) return false;
    const long double ticks = (static_cast<long double>(base.denominator) * rate.denominator)
                            / (static_cast<long double>(base.numerator) * rate.numerator);
    if (!std::isfinite(ticks) || ticks < 1) return false;
    const auto first = video.frames.front().pts;
    for (std::size_t i = 0; i < video.frames.size(); ++i) {
        const auto &frame = video.frames[i];
        if (frame.pts < first) return false;
        const auto delta = std::uint64_t(frame.pts) - std::uint64_t(first);
        // Keep tick comparisons precise even where long double is binary64.
        if (delta > (1ULL << 40) || std::abs(static_cast<long double>(delta) - i * ticks) > 0.500001L)
            return false;
        if (frame.duration > 0 && std::abs(static_cast<long double>(frame.duration) - ticks) > 0.500001L)
            return false;
    }
    return true;
}
}

// Validate media metadata and timing, then convert oriented RGBA to ARGB.
iiSharedCanvas::DecodedVideoResult VideoDecoder::decode(
    std::span<const std::uint8_t> encoded, const iiSharedCanvas::VideoDecodeRequest &request)
{
    using namespace iiSharedCanvas;
    visual::video::Limits limits;
    limits.input_bytes = boundedSize(request.limits.maxInputBytes);
    limits.decoded_bytes = boundedSize(request.limits.maxDecodedBytes);
    limits.frames = request.limits.maxFrames;
    const auto maxPixels = request.limits.maxPixelsPerFrame;
    const auto maxPixelBytes = maxPixels > std::numeric_limits<std::uint64_t>::max() / 4
        ? std::numeric_limits<std::uint64_t>::max() : maxPixels * 4;
    limits.image.pixel_bytes = boundedSize(std::min(maxPixelBytes, request.limits.maxDecodedBytes));
    if (request.cancelled && request.cancelled()) return failure(MediaIoCode::Cancelled, "video decoding was cancelled");
    const auto display = visual::video::inspect_display(encoded, limits);
    if (!display) return failure(display.error());
    if (request.cancelled && request.cancelled()) return failure(MediaIoCode::Cancelled, "video decoding was cancelled");
    const auto aspect = display->sample_aspect_ratio;
    const auto turns = quarterTurns(*display);
    if ((aspect.numerator != 0 && (aspect.numerator <= 0 || aspect.denominator <= 0
                                   || aspect.numerator != aspect.denominator))
        || !turns || (!display->rotation_tag.empty() && display->rotation_tag != "0")
        || display->video.spatial.projection != visual::spatial::Projection::rectilinear
        || display->video.spatial.stereo != visual::spatial::StereoLayout::mono)
        return failure(MediaIoCode::UnsupportedFeature, "video display transform or spatial layout requires normalization");
    const auto decoded = visual::video::decode_with_timing(encoded, limits, request.cancelled);
    if (!decoded) return failure(decoded.error());
    if (decoded->frame_display_matrix_differs)
        return failure(MediaIoCode::UnsupportedFeature, "video has a frame display matrix that differs from the stream");
    const auto &video = decoded->video;
    const auto source_rate = video.info.frame_rate, time_base = video.info.time_base;
    if (decoded->used_fallback_timestamps || video.frames.empty() ||
        source_rate.numerator <= 0 || source_rate.denominator <= 0 ||
        time_base.numerator <= 0 || time_base.denominator <= 0)
        return failure(MediaIoCode::UnsupportedFeature, "video has no reliable presentation timing");
    const FrameRate rate = request.frameRate.value_or(FrameRate{std::uint32_t(source_rate.numerator),
                                                                std::uint32_t(source_rate.denominator)});
    const auto first_pts = video.frames.front().pts;
    long double previous = -1;
    for (const auto& frame : video.frames) {
        const auto delta = static_cast<long double>(frame.pts) - static_cast<long double>(first_pts);
        if (delta < 0 || delta > (1ULL << 40) || delta <= previous)
            return failure(MediaIoCode::UnsupportedFeature, "video timestamps are not strictly ordered");
        previous = delta;
    }
    const auto nominal_ticks = static_cast<long double>(time_base.denominator) * source_rate.denominator /
                               (static_cast<long double>(time_base.numerator) * source_rate.numerator);
    const auto last_duration = video.frames.back().duration > 0
        ? static_cast<long double>(video.frames.back().duration) : nominal_ticks;
    const bool exact_frames = constantTiming(video) && sameRate(rate, source_rate);
    // A container may quantize a constant-rate frame to the nearest timestamp
    // tick. Preserve that sequence directly instead of resampling its jitter.
    const auto output_length = exact_frames ? static_cast<long double>(video.frames.size()) :
        (previous + last_duration) * time_base.numerator * rate.numerator /
        (static_cast<long double>(time_base.denominator) * rate.denominator);
    if (!std::isfinite(output_length) || output_length <= 0 ||
        output_length > static_cast<long double>(request.limits.maxFrames) + 1e-9L)
        return failure(MediaIoCode::LimitExceeded, "resampled video exceeds the frame count limit");
    const auto total = static_cast<std::size_t>(std::max(1.L, std::ceil(output_length - 1e-9L)));
    const auto start = std::size_t(request.firstFrame);
    if (start >= total) return failure(MediaIoCode::InvalidData, "requested frame range is unavailable");
    const auto available = total - start;
    const auto count = request.frameCount ? std::size_t(*request.frameCount) : available;
    if (count == 0 || count > available) return failure(MediaIoCode::InvalidData, "requested frame range is incomplete");
    const auto& first_image = video.frames.front().image;
    const auto frame_bytes = std::uint64_t(first_image.width) * first_image.height * 4;
    if (!frame_bytes || frame_bytes > request.limits.maxDecodedBytes ||
        count > request.limits.maxDecodedBytes / frame_bytes)
        return failure(MediaIoCode::LimitExceeded, "resampled video exceeds the decoded byte limit");
    DecodedVideoResult output;
    output.video.frameRate = rate;
    output.video.omittedAudioStreams = display->audio_stream_count;
    output.video.frames.reserve(count);
    if (aspect.numerator == 0) output.result.warnings.emplace_back("unspecified sample aspect ratio assumed square");
    if (*turns) output.result.warnings.emplace_back("right-angle display rotation normalized to upright pixels");
    if (!exact_frames)
        output.result.warnings.emplace_back("video timing sampled at a constant frame rate");
    if (std::any_of(video.frames.begin(), video.frames.end(), [](const auto &frame) { return frame.duration <= 0; }))
        output.result.warnings.emplace_back("missing frame duration assumed to match the constant frame rate");
    std::size_t source_index = 0;
    for (std::size_t i = start; i < start + count; ++i) {
        if (request.cancelled && request.cancelled()) return failure(MediaIoCode::Cancelled, "video decoding was cancelled");
        // Hold each source image until the next presentation timestamp.
        const auto target = static_cast<long double>(i) * rate.denominator * time_base.denominator /
                            (static_cast<long double>(rate.numerator) * time_base.numerator);
        if (exact_frames) source_index = i;
        else while (source_index + 1 < video.frames.size() &&
                    static_cast<long double>(video.frames[source_index + 1].pts) - first_pts <= target + .500001L)
            ++source_index;
        const auto &image = video.frames[source_index].image;
        if (!image.width || !image.height || image.width > std::uint32_t(std::numeric_limits<int>::max())
            || image.height > std::uint32_t(std::numeric_limits<int>::max())
            || image.rgba.size() != std::uint64_t(image.width) * image.height * 4)
            return failure(MediaIoCode::InvalidData, "decoder returned an invalid RGBA frame");
        const auto width = image.width, height = image.height;
        auto frame = makeRasterLayer(int(*turns % 2 ? height : width), int(*turns % 2 ? width : height));
        for (std::uint32_t y = 0; y < height; ++y) for (std::uint32_t x = 0; x < width; ++x) {
            const auto offset = (std::size_t(y) * width + x) * 4;
            std::uint32_t dx = x, dy = y;
            if (*turns == 1) { dx = y; dy = width - 1 - x; }
            else if (*turns == 2) { dx = width - 1 - x; dy = height - 1 - y; }
            else if (*turns == 3) { dx = height - 1 - y; dy = x; }
            frame.pixels[std::size_t(dy) * std::size_t(frame.width) + dx] = (std::uint32_t(image.rgba[offset + 3]) << 24)
                | (std::uint32_t(image.rgba[offset]) << 16) | (std::uint32_t(image.rgba[offset + 1]) << 8)
                | std::uint32_t(image.rgba[offset + 2]);
        }
        output.video.frames.push_back(std::move(frame));
    }
    return output;
}
} // namespace congregation::native

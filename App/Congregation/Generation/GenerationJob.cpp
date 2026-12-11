#include "GenerationJob.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace congregation::native {
namespace {
bool area(int width, int height, std::size_t& count) {
    if (width <= 0 || height <= 0) return false;
    const auto w = std::size_t(width), h = std::size_t(height);
    if (w > std::numeric_limits<std::size_t>::max() / h) return false;
    count = w * h;
    return true;
}
}

std::expected<int, std::string> generation_duration_frames(double seconds, int fps) {
    if (!std::isfinite(seconds) || fps < 1 || fps > 120 || seconds <= 0)
        return std::unexpected("The video duration or frame rate is invalid");
    const auto frames = seconds * fps;
    const auto rounded = std::round(frames);
    if (!std::isfinite(frames) || rounded < 2 || rounded > 4096 || std::abs(frames - rounded) > 0.0001)
        return std::unexpected("Choose a duration containing a whole number of frames");
    return static_cast<int>(rounded);
}

std::expected<GenerationJobResult, std::string> execute_generation_job(
    const GenerationJobRequest& request, const GenerationJobBackend& backend, const std::atomic_bool& cancelled) {
    if (!backend || !request.model.is_absolute() || request.model.lexically_normal() != request.model ||
        request.prompt.size() > 32000 || request.negative_prompt.size() > 32000 ||
        request.prompt.find('\0') != std::string::npos || request.negative_prompt.find('\0') != std::string::npos ||
        request.prompt.find_first_not_of(" \t\r\n") == std::string::npos || !request.maximum_output_bytes)
        return std::unexpected("The generation request is incomplete");
    if (cancelled.load()) return std::unexpected("Generation was cancelled");
    if (request.width < 64 || request.height < 64 || request.width > 4096 || request.height > 4096 ||
        request.width % 8 || request.height % 8 || request.steps < 1 || request.steps > 1000 ||
        request.seed < -1 || request.seed > 4294967295LL ||
        !std::isfinite(request.guidance) || request.guidance < 0 || request.guidance > 100 ||
        !std::isfinite(request.image_strength) || request.image_strength <= 0 || request.image_strength > 1)
        return std::unexpected("The generation settings are invalid");
    const bool video = request.operation == GenerationOperation::video;
    const bool inpaint = request.operation == GenerationOperation::inpaint;
    if (request.operation != GenerationOperation::image && !video && !inpaint)
        return std::unexpected("The generation operation is unsupported");
    if (video && (request.frames < 2 || request.frames > 4096 || request.fps < 1 || request.fps > 120))
        return std::unexpected("The video duration or frame rate is invalid");
    std::size_t pixels = 0;
    if (!area(request.width, request.height, pixels)) return std::unexpected("The generation dimensions are invalid");
    const auto count = video ? std::size_t(request.frames) : std::size_t(1);
    if (pixels > request.maximum_output_bytes / sizeof(std::uint32_t) / count)
        return std::unexpected("The requested output exceeds the generation memory budget");
    if (inpaint) {
        std::size_t source_pixels = 0;
        if (!area(request.source.width, request.source.height, source_pixels) ||
            source_pixels > request.maximum_output_bytes / 4 ||
            request.source.rgba.size() != source_pixels * 4 || request.source.selection.size() != source_pixels ||
            std::ranges::none_of(request.source.selection, [](std::uint8_t value) { return value != 0; }))
            return std::unexpected("The inpaint source or selection is invalid");
    }
    try {
        auto result = backend(request, cancelled);
        if (!result) return std::unexpected(result.error());
        if (cancelled.load()) return std::unexpected("Generation was cancelled");
        if (result->frames.size() != count || result->fps != (video ? request.fps : 0))
            return std::unexpected("Generation returned an incomplete result");
        for (const auto& frame : result->frames) {
            std::size_t frame_pixels = 0;
            if (!area(frame.width, frame.height, frame_pixels) || frame.pixels.size() != frame_pixels ||
                frame_pixels > request.maximum_output_bytes / 4 / count)
                return std::unexpected("Generation returned invalid pixels");
            if (!inpaint && (frame.x != 0 || frame.y != 0 || frame.width != request.width || frame.height != request.height))
                return std::unexpected("Generation returned unexpected dimensions");
            if (inpaint) {
                if (frame.x < 0 || frame.y < 0 || frame.x > request.source.width - frame.width ||
                    frame.y > request.source.height - frame.height)
                    return std::unexpected("The inpaint patch is outside the source");
                for (int y = 0; y < request.source.height; ++y) for (int x = 0; x < request.source.width; ++x) {
                    const auto coverage = request.source.selection[std::size_t(y) * request.source.width + x];
                    const bool inside = x >= frame.x && y >= frame.y && x - frame.x < frame.width && y - frame.y < frame.height;
                    if (!inside) { if (coverage) return std::unexpected("The inpaint patch omitted selected pixels"); continue; }
                    const auto pixel = frame.pixels[std::size_t(y - frame.y) * frame.width + (x - frame.x)];
                    if (std::uint8_t(pixel >> 24) != coverage)
                        return std::unexpected("The inpaint patch changed the selection coverage");
                }
            }
        }
        return result;
    } catch (const std::exception& error) { return std::unexpected(std::string("Generation failed: ") + error.what()); }
}
} // namespace congregation::native

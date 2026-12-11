#include "GenerationApply.h"
#include "Canvas/Artwork.h"

#include <cstdint>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<void, std::string> apply_generation_result(
    Artwork& artwork, GenerationJobResult result, int origin_x, int origin_y,
    iiSharedCanvas::FrameIndex frame) {
    const bool video = result.fps > 0;
    if (result.fps < 0 || result.fps > 120 || result.frames.empty() ||
        (!video && result.frames.size() != 1) || (video && result.frames.size() < 2))
        return std::unexpected("The generated result is incomplete");
    const auto width = result.frames.front().width, height = result.frames.front().height;
    if (width <= 0 || height <= 0 ||
        std::uint64_t(width) * std::uint64_t(height) > std::numeric_limits<std::size_t>::max())
        return std::unexpected("The generated dimensions are invalid");
    const auto pixels = std::size_t(width) * std::size_t(height);
    for (const auto& value : result.frames) {
        if (value.width != width || value.height != height || value.pixels.size() != pixels ||
            (video && (value.x != 0 || value.y != 0)))
            return std::unexpected("The generated pixels are incomplete");
    }
    bool applied = false;
    if (video) {
        std::vector<::RasterLayer> frames;
        frames.reserve(result.frames.size());
        for (auto& value : result.frames)
            frames.push_back({value.width, value.height, std::move(value.pixels)});
        applied = artwork.import_generated_video(std::move(frames), result.fps, origin_x, origin_y, frame);
    } else {
        auto& value = result.frames.front();
        ::RasterLayer image{value.width, value.height, std::move(value.pixels)};
        applied = artwork.import_pixels(std::move(image), "Generated image",
            double(origin_x) + value.x, double(origin_y) + value.y);
    }
    if (!applied) return std::unexpected(artwork.error().empty() ? "Cannot add the generated result" : artwork.error());
    return {};
}
}

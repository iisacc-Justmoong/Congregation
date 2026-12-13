#include "LocalDiffusionJob.h"

#include <Generation/ImageFilterGeneration.hpp>
#include <Generation/NativeDiffusion.hpp>
#include <Generation/NativeVideo.hpp>
#include <limits>
#include <span>

namespace congregation::native {
namespace {
std::expected<GeneratedFrame, std::string> rgb_frame(int width, int height, std::span<const std::uint8_t> rgb) {
    if (width <= 0 || height <= 0 || std::size_t(width) > std::numeric_limits<std::size_t>::max() / std::size_t(height))
        return std::unexpected("The generation engine returned invalid dimensions");
    const auto count = std::size_t(width) * std::size_t(height);
    if (count > std::numeric_limits<std::size_t>::max() / 3 || rgb.size() != count * 3)
        return std::unexpected("The generation engine returned incomplete RGB pixels");
    GeneratedFrame frame{0, 0, width, height, std::vector<std::uint32_t>(count)};
    for (std::size_t i = 0; i < count; ++i)
        frame.pixels[i] = 0xff000000U | (std::uint32_t(rgb[i * 3]) << 16) |
                          (std::uint32_t(rgb[i * 3 + 1]) << 8) | rgb[i * 3 + 2];
    return frame;
}
}

std::expected<GenerationJobResult, std::string> execute_local_diffusion_job(
    const GenerationJobRequest& input, const std::atomic_bool& cancelled) {
    using namespace iiLocalDiffusion;
    try {
        if (input.operation == GenerationOperation::video) {
            NativeVideoRequest request;
            request.modelPath = input.model; request.assetCacheDirectory = input.cache_directory;
            request.width = input.width; request.height = input.height; request.steps = input.steps;
            request.guidanceScale = input.guidance;
            NativeVideoShot shot;
            shot.prompt = input.prompt; shot.negativePrompt = input.negative_prompt;
            shot.seed = input.seed; shot.frames = input.frames; shot.fps = input.fps;
            request.shots.push_back(std::move(shot));
            GenerationJobResult output; output.fps = input.fps;
            output.frames.reserve(std::size_t(input.frames));
            std::string problem;
            const auto result = generateNativeVideo(request, cancelled, {}, [&](std::size_t index, int frame,
                int width, int height, std::span<const std::uint8_t> bytes) {
                if (!problem.empty() || index != 0 || frame != int(output.frames.size()) ||
                    output.frames.size() >= std::size_t(input.frames)) {
                    problem = "The video engine returned frames out of order"; return;
                }
                auto pixels = rgb_frame(width, height, bytes);
                if (!pixels) { problem = pixels.error(); return; }
                output.frames.push_back(std::move(*pixels));
            });
            if (result.cancelled || cancelled.load()) return std::unexpected("Generation was cancelled");
            if (!result.error.empty()) return std::unexpected(result.error);
            if (!problem.empty()) return std::unexpected(problem);
            return output;
        }
        NativeGenerationRequest request;
        request.modelPath = input.model; request.prompt = input.prompt;
        request.width = input.width; request.height = input.height;
        request.steps = input.steps; request.seed = input.seed;
        NativeGenerationOptions options;
        options.negativePrompt = input.negative_prompt; options.defaultModifiers = false;
        NativeModelComponents components;
        components.hires = false; components.guidanceScale = input.guidance;
        const auto package = prepareNativeImagePackage(request, input.cache_directory, components, cancelled);
        if (cancelled.load()) return std::unexpected("Generation was cancelled");
        if (input.operation == GenerationOperation::inpaint) {
            ImageFilterGenerationRequest filter;
            filter.source = {input.source.width, input.source.height, input.source.rgba};
            filter.selection = {input.source.width, input.source.height, input.source.selection};
            filter.generation = package.request; filter.options = options; filter.components = package.components;
            filter.imageStrength = input.image_strength;
            auto conditioning = MaskedImageConditioningBuilder{}.execute(filter);
            if (!conditioning) return std::unexpected(conditioning.error());
            auto generated = GenerativeFilterExecution{}.execute(filter, *conditioning, cancelled);
            if (!generated) return std::unexpected(generated.error());
            auto normalized = GeneratedPatchNormalizer{}.execute(*conditioning, *generated);
            if (!normalized) return std::unexpected(normalized.error());
            const auto& patch = normalized->patch;
            const auto count = std::size_t(patch.width) * std::size_t(patch.height);
            if (patch.width <= 0 || patch.height <= 0 || patch.rgba.size() != count * 4)
                return std::unexpected("The inpaint engine returned an invalid patch");
            GeneratedFrame frame{normalized->bounds.x, normalized->bounds.y, patch.width, patch.height,
                                 std::vector<std::uint32_t>(count)};
            for (std::size_t i = 0; i < count; ++i)
                frame.pixels[i] = (std::uint32_t(patch.rgba[i * 4 + 3]) << 24) |
                    (std::uint32_t(patch.rgba[i * 4]) << 16) | (std::uint32_t(patch.rgba[i * 4 + 1]) << 8) |
                    patch.rgba[i * 4 + 2];
            return GenerationJobResult{{std::move(frame)}, 0};
        }
        NativeAdvancedControls advanced; advanced.hires = false;
        auto result = generateNativeAdvancedImage(package.request, options, package.components, advanced,
                                                   NativeComputeBackend::Automatic, cancelled);
        if (result.cancelled || cancelled.load()) return std::unexpected("Generation was cancelled");
        if (!result.error.empty()) return std::unexpected(result.error);
        auto frame = rgb_frame(result.width, result.height, result.rgb);
        if (!frame) return std::unexpected(frame.error());
        return GenerationJobResult{{std::move(*frame)}, 0};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("The generation engine failed: ") + error.what());
    }
}
} // namespace congregation::native

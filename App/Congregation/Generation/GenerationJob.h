#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace congregation::native {

enum class GenerationOperation { image, inpaint, video };

// Detached, straight-alpha source pixels and selection coverage. The region's
// origin is supplied separately by the document owner and is never mutated.
struct GenerationSource final {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba, selection;
};

// All model, input and execution authority is supplied by the caller. Values
// are immutable during execution; no live document or view is borrowed.
struct GenerationJobRequest final {
    GenerationOperation operation = GenerationOperation::image;
    std::filesystem::path model;
    // Explicit caller-owned cache; package extraction never modifies a model.
    std::filesystem::path cache_directory;
    std::string prompt, negative_prompt;
    int width = 0, height = 0, steps = 0, frames = 0, fps = 0;
    std::int64_t seed = 0;
    float guidance = 0, image_strength = 0;
    GenerationSource source;
    std::size_t maximum_output_bytes = 0;
};

// Owned ARGB pixels. For an inpaint result x/y are relative to the detached
// source; for other operations they must be zero. Frames are ordered in time.
struct GeneratedFrame final {
    int x = 0, y = 0, width = 0, height = 0;
    std::vector<std::uint32_t> pixels;
};
struct GenerationJobResult final {
    std::vector<GeneratedFrame> frames;
    int fps = 0;
};
using GenerationJobBackend = std::function<std::expected<GenerationJobResult, std::string>(
    const GenerationJobRequest&, const std::atomic_bool&)>;

// Convert an explicit duration and frame rate without silently rounding a
// fractional frame or exceeding the native engine's bounded result contract.
[[nodiscard]] std::expected<int, std::string> generation_duration_frames(double seconds, int fps);

// Validates a complete request, invokes exactly the injected backend, and
// checks every returned pixel buffer before handing ownership to the caller.
// Cancellation or invalid/partial output never yields a publishable result.
[[nodiscard]] std::expected<GenerationJobResult, std::string> execute_generation_job(
    const GenerationJobRequest&, const GenerationJobBackend&, const std::atomic_bool& cancelled);

} // namespace congregation::native

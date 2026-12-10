#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace congregation::native {

enum class SemanticModelInputScaling { byte_range, maximum_channel };
enum class SemanticModelOutputScaling { unit_interval, observed_range };

// Detached model configuration parsed from the caller's resource manifest.
// Paths are absolute and contain only validated basenames under its directory;
// the caller controls the files' lifetime and synchronization after return.
struct SemanticModelDescriptor final {
    std::filesystem::path parameters, weights;
    std::string parameter_sha256, weights_sha256, input_blob, output_blob;
    std::uint32_t width = 0, height = 0;
    std::array<float, 3> mean{}, standard_deviation{};
    SemanticModelInputScaling input_scaling = SemanticModelInputScaling::byte_range;
    SemanticModelOutputScaling output_scaling = SemanticModelOutputScaling::unit_interval;
};

// Both descriptors and inference options are values. They retain no file
// handles, mutable application state, worker, document or native window.
struct SemanticModelResources final {
    SemanticModelDescriptor subject, sky;
    unsigned threads = 0;
    std::array<std::uint8_t, 3> transparent_background{};
};

// Parse bounded JSON and bind its model basenames to an explicit absolute
// directory. Invalid schema, scaling, normalization, identity or paths return
// an error; this pure operation does not open files or change caller data.
[[nodiscard]] std::expected<SemanticModelResources, std::string>
parse_semantic_model_manifest(std::string_view bytes, const std::filesystem::path& directory);

// Read the manifest and verify each declared model's size and SHA-256 under an
// aggregate caller-supplied budget. Files are opened only during this call;
// the caller must keep the verified, trusted resources stable until inference.
// Missing, changed, oversized or corrupt data returns an error and no models.
[[nodiscard]] std::expected<SemanticModelResources, std::string>
load_semantic_model_resources(const std::filesystem::path& directory, std::size_t maximum_model_bytes);

} // namespace congregation::native

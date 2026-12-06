#pragma once

#include <iiVisualCodec/YolactNcnn.h>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace congregation::native {

// A detached model descriptor and its expected file digests. The caller owns
// the trusted directory and must keep files stable through inference.
struct ObjectInstanceResources final {
    ii::visual::vision::YolactNcnnModel model;
    std::string parameter_sha256, weights_sha256;
};

// Parse bounded JSON without opening files or retaining the input. Every model
// setting and safe basename comes from the caller's explicit manifest.
[[nodiscard]] std::expected<ObjectInstanceResources,std::string>
parse_object_instance_manifest(std::string_view bytes,const std::filesystem::path& directory);

// Read the caller's local manifest and check both model files under an
// aggregate byte budget. No network or document access occurs. Corrupt,
// missing or oversized resources return an error with no partial descriptor.
[[nodiscard]] std::expected<ObjectInstanceResources,std::string>
load_object_instance_resources(const std::filesystem::path& directory,std::size_t maximum_model_bytes);

} // namespace congregation::native

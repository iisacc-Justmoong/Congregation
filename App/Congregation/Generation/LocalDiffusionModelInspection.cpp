#include "LocalDiffusionModelInspection.h"

#include <ModelPackaging/ModelInspection.hpp>
#include <ModelPackaging/ModelPackaging.hpp>
#include <algorithm>
#include <exception>

namespace congregation::native {
std::expected<GenerationModelTraits, std::string> inspect_local_diffusion_model(
    const std::filesystem::path& path) {
    try {
        // The native image and video loaders require a checkpoint or shard
        // index file even when the SDK can inspect a Diffusers directory.
        // Leave directories unclassified until a native loader supports them.
        if (std::filesystem::is_directory(path)) return GenerationModelTraits{};
        const auto format = iild::detectModelContainer(path);
        if (format != "safetensors" && format != "gguf" && format != "pytorch" &&
            format != "safetensors-index" && format != "pytorch-index") return GenerationModelTraits{};
        const auto model = iild::inspectModel(path);
        GenerationModelTraits result;
        result.image = std::ranges::find(model.modalities, "image") != model.modalities.end();
        result.video = std::ranges::find(model.modalities, "video") != model.modalities.end();
        // Match the existing Society consumer's treatment of legacy,
        // unclassified checkpoints while never guessing video support.
        if (model.modalities.empty()) result.image = true;
        if (format == "safetensors-index") {
            const auto index = iild::inspectSafetensorsIndex(path);
            if (!iild::verifySafetensorsIndex(index)) return std::unexpected("The selected model shards changed");
            for (const auto& shard : index.shards) result.dependencies.push_back(path.parent_path() / shard.relativePath);
        } else if (format == "pytorch-index") {
            const auto index = iild::inspectPyTorchIndex(path);
            if (!iild::verifyPyTorchIndex(index)) return std::unexpected("The selected model shards changed");
            for (const auto& shard : index.shards) result.dependencies.push_back(path.parent_path() / shard.relativePath);
        }
        return result;
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot inspect model metadata: ") + error.what());
    }
}
} // namespace congregation::native

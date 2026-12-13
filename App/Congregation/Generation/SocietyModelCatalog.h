#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace congregation::native {

// Classification is supplied by the generation SDK. An empty diagnostic is
// not proof that the installed inference backend can execute the model.
struct GenerationModelTraits final {
    bool image = false;
    bool video = false;
    std::vector<std::filesystem::path> dependencies;
};

// Identifies one source object without reading its potentially large payload.
// The catalog and execution owner recheck every member before publication.
struct GenerationModelMember final {
    std::filesystem::path relative;
    std::uint64_t device = 0, object = 0, size = 0;
    std::filesystem::file_time_type modified{};
    // Metadata change time catches in-place writes even if mtime is restored.
    std::int64_t changed_seconds = 0, changed_nanoseconds = 0;
    bool directory = false;
    friend bool operator==(const GenerationModelMember&, const GenerationModelMember&) = default;
};

struct GenerationModel final {
    std::filesystem::path root, relative;
    bool image = false, video = false;
    std::vector<std::filesystem::path> dependencies;
    std::vector<GenerationModelMember> members;
};

using GenerationModelInspector = std::function<std::expected<GenerationModelTraits, std::string>(
    const std::filesystem::path&)>;

// Validate one explicitly chosen model without scanning unrelated models.
// The caller supplies the Society root and runs metadata inspection off the UI thread.
[[nodiscard]] std::expected<GenerationModel, std::string> inspect_generation_model(
    const std::filesystem::path& models_root, const std::filesystem::path& chosen,
    const GenerationModelInspector& inspect, std::size_t maximum_entries = 10000);

// Reads a bounded local Models section. The caller supplies the already
// validated Society section, metadata inspector and entry limit. Hidden items,
// redirected paths and unsupported formats are never selected. This operation
// does not download, change or execute a model and is intended for a worker.
[[nodiscard]] std::expected<std::vector<GenerationModel>, std::string> discover_generation_models(
    const std::filesystem::path& models_root, const GenerationModelInspector& inspect,
    std::size_t maximum_entries = 10000);

// Revalidates a selected model and its recorded members under the same Models
// root. It does not grant write permission, start inference or resolve a remote
// placeholder. The caller also rechecks the selected Society container.
[[nodiscard]] std::expected<std::filesystem::path, std::string> resolve_generation_model(
    const std::filesystem::path& models_root, const GenerationModel& model);

} // namespace congregation::native

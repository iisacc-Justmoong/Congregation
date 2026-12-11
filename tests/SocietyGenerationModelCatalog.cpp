#include <Generation/SocietyModelCatalog.h>
#include <Generation/LocalDiffusionModelInspection.h>
#include <iiFileProvider>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(const fs::path& path, const char* value) {
    std::ofstream out(path, std::ios::binary);
    out << value;
    if (!out) throw std::runtime_error("Cannot write test model");
}
}

int main(int argc, char** argv) {
    require(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory fixture(argv[1]);
    require(fixture.isValid(), "Cannot create model catalog fixture");
    const auto root = fs::canonical(fixture.path()) / "Models";
    fs::create_directories(root / "Checkpoint");
    fs::create_directories(root / "Checkpoint" / "package");
    fs::create_directories(root / ".private");
    put(root / "Checkpoint" / "image.safetensors", "image");
    put(root / "Checkpoint" / "video.gguf", "video");
    put(root / "Checkpoint" / "image.model.json", "image metadata");
    put(root / "Checkpoint" / "package" / "model_index.json", "package");
    put(root / "Checkpoint" / "package" / "weights.safetensors", "weights");
    put(root / "Checkpoint" / "ignored.onnx", "not supported");
    put(root / ".private" / "hidden.safetensors", "hidden");
#ifndef _WIN32
    fs::create_symlink(root / "Checkpoint" / "image.safetensors", root / "Checkpoint" / "redirect.gguf");
#endif
    const GenerationModelInspector inspect = [](const fs::path& path)
        -> std::expected<GenerationModelTraits, std::string> {
        if (path.filename() == "image.safetensors") return GenerationModelTraits{true, false, {}};
        if (path.filename() == "video.gguf") return GenerationModelTraits{false, true, {}};
        if (path.filename() == "package") return GenerationModelTraits{true, false, {}};
        return GenerationModelTraits{};
    };
    auto catalog = discover_generation_models(root, inspect);
    require(catalog && catalog->size() == 3, "Catalog did not filter or group model sources");
    const auto image = std::ranges::find_if(*catalog, [](const auto& item) {
        return item.relative.filename() == "image.safetensors";
    });
    const auto video = std::ranges::find_if(*catalog, [](const auto& item) {
        return item.relative.filename() == "video.gguf";
    });
    const auto package = std::ranges::find_if(*catalog, [](const auto& item) {
        return item.relative.filename() == "package";
    });
    require(image != catalog->end() && image->image && !image->video &&
            video != catalog->end() && video->video && !video->image && package != catalog->end(),
            "Model modalities were not preserved");
    require(resolve_generation_model(root, *image) && resolve_generation_model(root, *package),
            "An unchanged model was not resolved");
    require(bool(inspect_generation_model(root, root / "Checkpoint" / "video.gguf", inspect)),
            "An explicitly chosen model was not inspected");
    // Metadata inspection can understand a Diffusers directory, but the
    // actual native generation loaders currently accept files only.
    const auto unsupported = inspect_generation_model(root, root / "Checkpoint" / "package",
                                                       inspect_local_diffusion_model);
    require(!unsupported && unsupported.error().find("directory is not supported") != std::string::npos,
            "A native-unsupported model directory was offered for generation");
    require(!inspect_generation_model(root, fixture.path() / "outside.gguf", inspect),
            "A path outside Society Models was accepted");
    require(!resolve_generation_model(fixture.path(), *image), "A different storage root was accepted");
    // A writer can restore the original modification timestamp after replacing
    // bytes. The filesystem change time must still invalidate the selection.
    const auto video_path = root / "Checkpoint" / "video.gguf";
    const auto modified = fs::last_write_time(video_path);
    put(video_path, "other");
    fs::last_write_time(video_path, modified);
    require(!resolve_generation_model(root, *video), "A same-sized model change with a restored timestamp was accepted");
    put(root / "Checkpoint" / "image.model.json", "changed metadata");
    require(!resolve_generation_model(root, *image), "Changed model metadata was accepted");
    put(root / "Checkpoint" / "package" / "weights.safetensors", "changed weights");
    require(!resolve_generation_model(root, *package), "Changed package member was accepted");
    require(!discover_generation_models(root, inspect, 1), "Catalog entry limit was not enforced");
    require(!discover_generation_models(root, {}, 100), "A missing model inspector was accepted");
    return 0;
}

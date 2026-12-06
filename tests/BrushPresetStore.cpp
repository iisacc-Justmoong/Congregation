#include <Application/BrushPresetStore.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
// A tiny sampled tip makes persistence and selection observable without a GUI.
StoredBrushPreset brush(std::string id, std::string name) {
    BrushPreset preset;
    preset.name = std::move(name);
    preset.size = 2;
    preset.tip.width = 2;
    preset.tip.height = 1;
    preset.tip.mask = {std::byte{255}, std::byte{64}};
    return {std::move(id), std::move(preset)};
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create an isolated catalog directory");
    const auto path = directory.path() / "brush-presets.json";
    BrushPresetStoreRequest request; request.store = path;
    auto result = execute_brush_preset_store(request);
    check(result && result->entries.empty() && !result->original && !fs::exists(path),
          "reading a missing catalog created a file or entries");
    request.operation = BrushPresetStoreOperation::write;
    request.entries.push_back(brush("brush-1", "작업용"));
    result = execute_brush_preset_store(request);
    check(result && result->entries.size() == 1 && result->original && fs::is_regular_file(path),
          "exclusive catalog creation failed");
    const auto original = *result->original;
    request.operation = BrushPresetStoreOperation::read;
    result = execute_brush_preset_store(request);
    check(result && result->entries.size() == 1 && result->entries[0].id == "brush-1" &&
          result->entries[0].preset.name == "작업용" && result->entries[0].preset.tip.width == 2 &&
          result->entries[0].preset.tip.mask == request.entries[0].preset.tip.mask && result->original == original,
          "brush identity, Unicode name or sampled pixels did not round trip");
    request.operation = BrushPresetStoreOperation::write; request.original.reset();
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "exclusive creation overwrote an existing catalog");
    request.original = original;
    request.entries.push_back(brush("brush-2", "작업용"));
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "duplicate names were accepted or overwrote the catalog");
    request.entries.back() = brush("brush-1", "Other");
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "duplicate identities were accepted");
    request.entries.pop_back();
    request.entries[0].preset.tip.mask.clear();
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "an invalid sampled tip was saved");
    request.entries[0] = brush("brush-1", "작업용");
    request.entries[0].preset.size = 0;
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "an unpaintable zero-size preset was saved");
    request.entries[0] = brush("brush-1", "작업용");
    const auto newer = std::string{"{\"version\":2,\"entries\":[]}"};
    iiFileProvider::native::File::write(path, newer);
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == newer,
          "a stale writer overwrote another catalog");
    request.operation = BrushPresetStoreOperation::read;
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == newer,
          "an unsupported catalog version was silently replaced");
    iiFileProvider::native::File::write(path, "invalid json");
    check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == "invalid json",
          "a corrupt catalog was silently replaced");
    iiFileProvider::native::File::write(path, original);
    const auto link = directory.path() / "link.json";
    std::error_code error; fs::create_symlink(path, link, error);
    if (!error) {
        request.store = link;
        check(!execute_brush_preset_store(request), "reading a catalog symlink was allowed");
        request.operation = BrushPresetStoreOperation::write;
        check(!execute_brush_preset_store(request) && iiFileProvider::native::File::read(path) == original &&
              fs::is_symlink(fs::symlink_status(link)), "writing through a link changed its target");
    }
    request.store = "relative.json"; request.operation = BrushPresetStoreOperation::read;
    check(!execute_brush_preset_store(request), "a relative catalog path was accepted");
    std::cout << "BRUSH_PRESET_STORE_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

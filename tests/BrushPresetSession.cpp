#include <Application/BrushPresetSession.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
StoredBrushPreset brush(std::string id, std::string name) {
    BrushPreset preset; preset.name = std::move(name); preset.size = 2;
    preset.tip.width = 2; preset.tip.height = 1; preset.tip.mask = {std::byte{255}, std::byte{64}};
    return {std::move(id), std::move(preset)};
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create an isolated catalog directory");
    BrushPresetSessionState state{directory.path() / "brush-presets.json"};
    BrushPresetSessionRequest define; define.operation = BrushPresetSessionOperation::define;
    define.entry = brush("brush-1", "Sample");
    check(!execute_brush_preset_session(state, define) && !fs::exists(state.store),
          "an unloaded session accepted a definition");
    auto loaded = execute_brush_preset_session(state, {});
    check(loaded && state.loaded && state.entries.empty() && state.generation == 1 && !fs::exists(state.store),
          "loading an empty catalog changed storage or lost its generation");
    define.expected_generation = state.generation;
    auto saved = execute_brush_preset_session(state, define);
    check(saved && saved->id == "brush-1" && saved->generation == 2 && state.generation == 2 &&
          state.entries.size() == 1 && state.original && fs::is_regular_file(state.store),
          "a new brush was not committed and published together");
    const auto committed = *state.original;
    define.entry = brush("brush-2", "Second");
    check(!execute_brush_preset_session(state, define) && state.generation == 2 && state.entries.size() == 1 &&
          iiFileProvider::native::File::read(state.store) == committed,
          "a stale naming request changed session or storage");
    define.expected_generation = 2; define.entry.preset.name = "Sample";
    check(!execute_brush_preset_session(state, define) && state.generation == 2 &&
          iiFileProvider::native::File::read(state.store) == committed,
          "a duplicate name changed session or storage");
    define.entry.preset.name = "Second";
    const auto external = std::string{"{\"version\":1,\"entries\":[]}"};
    iiFileProvider::native::File::write(state.store, external);
    check(!execute_brush_preset_session(state, define) && state.generation == 2 && state.entries.size() == 1 &&
          iiFileProvider::native::File::read(state.store) == external,
          "an external writer was overwritten or partially published");
    iiFileProvider::native::File::write(state.store, committed);
    BrushPresetSessionState restored{state.store};
    check(execute_brush_preset_session(restored, {}) && restored.entries.size() == 1 &&
          restored.entries[0].preset.tip.mask == state.entries[0].preset.tip.mask,
          "a later session could not reload the saved brush");
    std::cout << "BRUSH_PRESET_SESSION_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

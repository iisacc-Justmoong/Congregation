#include <Application/PatternPresetSession.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
StoredPatternPreset pattern(std::string id, std::string name, std::uint32_t color) {
    return {std::move(id), std::move(name), makeRasterLayer(1, 1, color)};
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create isolated pattern session resources");
    PatternPresetSessionState state{directory.path() / "patterns.json"};
    PatternPresetSessionRequest define;
    define.operation = PatternPresetSessionOperation::define;
    define.entry = pattern("pattern-1", "First", 0x80112233U);
    check(!execute_pattern_preset_session(state, define) && !state.loaded,
          "an unloaded session accepted a definition");
    auto loaded = execute_pattern_preset_session(state, {});
    check(loaded && state.loaded && state.entries.empty() && state.generation == 1 && !fs::exists(state.store),
          "loading an empty session wrote a file or lost its generation");
    define.expected_generation = state.generation;
    auto saved = execute_pattern_preset_session(state, define);
    check(saved && saved->id == "pattern-1" && saved->generation == 2 && state.entries.size() == 1 && state.original,
          "a valid pattern definition was not committed");
    const auto original = *state.original;
    define.entry = pattern("pattern-2", "Second", 0xff99aabbU);
    check(!execute_pattern_preset_session(state, define) && state.generation == 2 &&
              state.entries.size() == 1 && iiFileProvider::native::File::read(state.store) == original,
          "a stale session generation changed the catalog");
    define.expected_generation = state.generation;
    define.entry.name = "First";
    check(!execute_pattern_preset_session(state, define) && state.generation == 2 &&
              iiFileProvider::native::File::read(state.store) == original,
          "a duplicate name changed the catalog or session");
    PatternPresetSessionState restored{state.store};
    check(bool(execute_pattern_preset_session(restored, {})) && restored.entries.size() == 1 &&
              restored.entries[0].tile.pixels == std::vector<std::uint32_t>{0x80112233U},
          "a new session did not restore the exact pattern tile");
    const std::string newer = "{\"version\":2,\"entries\":[]}";
    iiFileProvider::native::File::write(state.store, newer);
    define.entry.name = "Second";
    check(!execute_pattern_preset_session(state, define) && state.generation == 2 &&
              state.entries.size() == 1 && iiFileProvider::native::File::read(state.store) == newer,
          "a concurrent catalog replacement was overwritten");
    std::cout << "PATTERN_PRESET_SESSION_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

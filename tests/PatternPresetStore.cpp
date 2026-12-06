#include <Application/PatternPresetStore.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

// Each test owns its tiny tile and isolated storage directory; no user catalog
// or system resource is opened by this fixture.
StoredPatternPreset pattern(std::string id, std::string name) {
    auto tile = makeRasterLayer(2, 1, 0);
    tile.pixels = {0xffff0000U, 0x800040ffU};
    return {std::move(id), std::move(name), std::move(tile)};
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create an isolated pattern catalog directory");
    const auto path = directory.path() / "patterns.json";
    PatternPresetStoreRequest request; request.store = path;
    auto result = execute_pattern_preset_store(request);
    check(result && result->entries.empty() && !result->original && !fs::exists(path),
          "reading a missing pattern catalog changed storage");
    request.operation = PatternPresetStoreOperation::write;
    request.entries.push_back(pattern("pattern-1", "작업용 패턴"));
    result = execute_pattern_preset_store(request);
    check(result && result->original && fs::is_regular_file(path), "cannot create a pattern catalog");
    const auto original = *result->original;
    request.operation = PatternPresetStoreOperation::read;
    result = execute_pattern_preset_store(request);
    check(result && result->original == original && result->entries.size() == 1 &&
              result->entries[0].id == "pattern-1" && result->entries[0].name == "작업용 패턴" &&
              result->entries[0].tile.width == 2 && result->entries[0].tile.height == 1 &&
              result->entries[0].tile.pixels == request.entries[0].tile.pixels,
          "pattern identity, Unicode name, color or alpha did not survive reopening");
    request.operation = PatternPresetStoreOperation::write; request.original.reset();
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "exclusive creation overwrote a pattern catalog");
    request.original = original;
    request.entries.push_back(pattern("pattern-2", "작업용 패턴"));
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "a duplicate pattern name replaced the catalog");
    request.entries.back() = pattern("pattern-1", "Other");
    check(!execute_pattern_preset_store(request), "duplicate pattern identities were accepted");
    request.entries.pop_back(); request.entries[0].tile.pixels.clear();
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == original,
          "an invalid pattern tile replaced the catalog");
    request.entries[0] = pattern("pattern-1", "작업용 패턴");
    const std::string newer = "{\"version\":2,\"entries\":[]}";
    iiFileProvider::native::File::write(path, newer);
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == newer,
          "a stale pattern writer replaced newer contents");
    request.operation = PatternPresetStoreOperation::read;
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == newer,
          "an unsupported pattern catalog was replaced");
    const std::string huge = "{\"version\":1,\"entries\":[{\"id\":\"x\",\"name\":\"X\",\"width\":2147483647,\"height\":2147483647,\"pixels\":\"\"}]}";
    iiFileProvider::native::File::write(path, huge);
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == huge,
          "oversized pattern dimensions were accepted or changed");
    const std::string bad_pixels = "{\"version\":1,\"entries\":[{\"id\":\"x\",\"name\":\"X\",\"width\":1,\"height\":1,\"pixels\":\"gg000000\"}]}";
    iiFileProvider::native::File::write(path, bad_pixels);
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == bad_pixels,
          "invalid encoded pattern pixels were accepted or changed");
    iiFileProvider::native::File::write(path, "invalid json");
    check(!execute_pattern_preset_store(request) && iiFileProvider::native::File::read(path) == "invalid json",
          "a corrupt pattern catalog was replaced");
    iiFileProvider::native::File::write(path, original);
    const auto link = directory.path() / "link.json";
    std::error_code error; fs::create_symlink(path, link, error);
    if (!error) {
        request.store = link;
        check(!execute_pattern_preset_store(request), "reading through a catalog link was allowed");
        request.operation = PatternPresetStoreOperation::write;
        check(!execute_pattern_preset_store(request) && fs::is_symlink(fs::symlink_status(link)) &&
                  iiFileProvider::native::File::read(path) == original,
              "writing through a catalog link modified its target");
    }
    request.store = "relative.json"; request.operation = PatternPresetStoreOperation::read;
    check(!execute_pattern_preset_store(request), "a relative pattern catalog path was accepted");
    std::cout << "PATTERN_PRESET_STORE_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

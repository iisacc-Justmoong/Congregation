#include <Application/PixelRatioSession.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create ratio-session resources");
    const auto path = directory.path() / "ratios.json";
    const std::vector<PixelRatioEntry> defaults{{"square", "Square", 1, 1, true}, {"pal", "PAL", 10, 11, true}};
    PixelRatioSessionState owner{path, defaults};
    PixelRatioSessionRequest request;
    auto result = execute_pixel_ratio_session(owner, request);
    check(result && owner.loaded && result->entries == defaults && result->generation == 1 && !std::filesystem::exists(path),
          "loading absent settings did not produce defaults without creating a file");
    request = {PixelRatioSessionOperation::define, result->generation, "custom", "작업용", "1.25"};
    result = execute_pixel_ratio_session(owner, request);
    check(result && result->generation == 2 && result->entries.size() == 3 && std::filesystem::is_regular_file(path),
          "defining a preset did not persist and publish one generation");
    const auto saved = iiFileProvider::native::File::read(path);
    const auto catalog = owner.entries;
    request = {PixelRatioSessionOperation::erase, 1, "custom"};
    check(!execute_pixel_ratio_session(owner, request) && owner.entries == catalog && owner.generation == 2 &&
          iiFileProvider::native::File::read(path) == saved, "a stale menu choice changed settings");
    PixelRatioSessionState second{path, defaults};
    result = execute_pixel_ratio_session(second, {});
    check(result && second.entries == catalog, "another owner could not read the catalog");
    request = {PixelRatioSessionOperation::erase, owner.generation, "pal"};
    result = execute_pixel_ratio_session(owner, request);
    check(result && result->entries.size() == 2 && result->generation == 3, "default deletion failed");
    const auto updated = iiFileProvider::native::File::read(path);
    request = {PixelRatioSessionOperation::erase, second.generation, "custom"};
    check(!execute_pixel_ratio_session(second, request) && second.entries == catalog && second.generation == 1 &&
          iiFileProvider::native::File::read(path) == updated, "a second owner overwrote newer settings");
    request = {PixelRatioSessionOperation::reset_append, owner.generation};
    result = execute_pixel_ratio_session(owner, request);
    check(result && result->entries.size() == 3, "append did not restore the missing default and keep the custom ratio");
    request = {PixelRatioSessionOperation::reset_replace, owner.generation};
    result = execute_pixel_ratio_session(owner, request);
    check(result && result->entries == defaults, "replace did not restore only the defaults");
    const auto before = owner.entries; const auto generation = owner.generation;
    const auto current = iiFileProvider::native::File::read(path);
    result = execute_pixel_ratio_session(owner, request = {PixelRatioSessionOperation::reset_replace, generation});
    check(result && owner.entries == before && owner.generation == generation && iiFileProvider::native::File::read(path) == current,
          "a no-op reset created an unnecessary settings write or generation");
    iiFileProvider::native::File::write(path, "invalid json");
    result = execute_pixel_ratio_session(owner, {});
    check(!result && owner.entries == before && owner.generation == generation &&
          iiFileProvider::native::File::read(path) == "invalid json", "a failed reload destroyed prior state or data");
    std::cout << "PIXEL_RATIO_SESSION_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

#include <Application/PixelRatioStore.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create temporary settings directory");
    const auto path = directory.path() / "pixel-ratios.json";
    const std::vector<PixelRatioEntry> defaults{{"square", "Square", 1, 1, true},
                                                {"broadcast", "Broadcast", 10, 11, true}};
    const std::vector<PixelRatioEntry> chosen{{"square", "Square", 1, 1, true},
                                              {"custom", "작업용", 5, 4, false}};
    PixelRatioStoreRequest request; request.store = path; request.defaults = defaults;
    auto result = execute_pixel_ratio_store(request);
    check(result && result->entries == defaults && !result->original && !fs::exists(path),
          "reading missing settings created a file or lost defaults");
    request.operation = PixelRatioStoreOperation::write; request.entries = chosen;
    result = execute_pixel_ratio_store(request);
    check(result && result->entries == chosen && result->original && fs::is_regular_file(path),
          "exclusive creation did not save the requested ordered catalog");
    const auto original = *result->original;
    request.operation = PixelRatioStoreOperation::read;
    result = execute_pixel_ratio_store(request);
    check(result && result->entries == chosen && result->original == original,
          "Unicode names, deleted defaults or saved order did not round trip");
    request.operation = PixelRatioStoreOperation::write; request.original.reset();
    check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == original,
          "exclusive creation replaced an existing file");
    request.original = original; request.entries = defaults;
    const auto newer = std::string{"{\"version\":2,\"entries\":[]}"};
    iiFileProvider::native::File::write(path, newer);
    check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == newer,
          "stale settings overwrote another writer");
    request.operation = PixelRatioStoreOperation::read;
    check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == newer,
          "an unsupported version was silently replaced");
    iiFileProvider::native::File::write(path, "invalid json");
    check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == "invalid json",
          "corrupt settings were silently replaced");
    iiFileProvider::native::File::write(path, original);
    request.operation = PixelRatioStoreOperation::write; request.original = original;
    request.entries = chosen; request.entries.back().denominator = 0;
    check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == original,
          "an invalid catalog overwrote valid settings");
    const auto link = directory.path() / "link.json";
    std::error_code error; fs::create_symlink(path, link, error);
    if (!error) {
        request.store = link; request.operation = PixelRatioStoreOperation::read;
        check(!execute_pixel_ratio_store(request), "reading a settings symlink was allowed");
        request.operation = PixelRatioStoreOperation::write; request.entries = defaults;
        check(!execute_pixel_ratio_store(request) && iiFileProvider::native::File::read(path) == original &&
              fs::is_symlink(fs::symlink_status(link)), "writing through a link changed its target");
    }
    request.store = "relative.json"; request.operation = PixelRatioStoreOperation::read;
    check(!execute_pixel_ratio_store(request), "a relative settings path was accepted");
    std::cout << "PIXEL_RATIO_STORE_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

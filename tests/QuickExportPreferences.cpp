#include <Preferences/Preferences.h>
#include <iiFileProvider>

#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using congregation::Preferences;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::string utf8(const fs::path& path) {
    const auto value = path.u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::u8path(argv[1]));
    check(directory.isValid(), "cannot prepare preference resources");
    const auto store = directory.path() / "preferences.ini";
    const auto storage = directory.path() / "canvas";
    iiFileProvider::native::File::write(store,
        "[Export]\nquickJpegQuality=86\nquickJpegMatte=4279255104\nquickJpegDirectory=" +
        utf8(directory.path()) + "\n");
    const Preferences loaded(store, storage);
    check(loaded.quick_export.quality == 86 && loaded.quick_export.matte_argb == 4279255104U &&
          loaded.quick_export.directory == directory.path(), "saved quick export values were not loaded");
    iiFileProvider::native::File::write(store,
        "[Export]\nquickJpegQuality=101\nquickJpegMatte=255\nquickJpegDirectory=../relative\n");
    const Preferences invalid(store, storage);
    check(invalid.quick_export.quality == -1 && invalid.quick_export.matte_argb == 0xffffffffU &&
          invalid.quick_export.directory.empty(), "invalid quick export values did not use safe defaults");
    std::cout << "QUICK_EXPORT_PREFERENCES_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

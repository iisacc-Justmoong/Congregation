#include <Canvas/LayerQuickExportFiles.h>
#include <iiFileProvider>

#include <array>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::u8path(argv[1]));
    check(directory.isValid(), "cannot prepare export resources");
    const auto image = [](std::string label, std::uint8_t byte) {
        return QuickExportImage{std::move(label), {}, {byte}, {}};
    };
    const std::array assets{image("Same", 1), image("same", 2), image("CON", 3), image("../bad:name", 4)};
    const auto result = publish_quick_export(directory.path(), assets);
    check(result.ok() && result.written.size() == 4, "quick export did not publish every asset");
    check(result.written[0].filename() == "Same.jpg" && result.written[1].filename() == "same-2.jpg" &&
          result.written[2].filename() == "_CON.jpg", "quick export filenames are not portable and unique");
    for (std::size_t i = 0; i < result.written.size(); ++i) {
        check(result.written[i].parent_path() == directory.path(), "quick export escaped the chosen directory");
        check(iiFileProvider::native::File::read(result.written[i]) == std::string(1, char(i + 1)),
              "quick export published incorrect bytes");
    }
    const auto conflict = publish_quick_export(directory.path(), assets);
    check(!conflict.ok() && conflict.written.empty() &&
          iiFileProvider::native::File::read(result.written[0]) == std::string(1, char(1)),
          "quick export overwrote an existing asset or did not preflight all paths");
    const std::array bad{image("Fresh", 5), image("Same", 6)};
    check(!publish_quick_export(directory.path(), bad).ok() && !fs::exists(directory.path() / "Fresh.jpg"),
          "quick export wrote an earlier asset before detecting a later conflict");
    check(!publish_quick_export(directory.path() / "Same.jpg", assets).ok() &&
          !publish_quick_export(directory.path(), std::span<const QuickExportImage>{}).ok(),
          "quick export accepted an invalid destination or empty request");
    std::cout << "LAYER_QUICK_EXPORT_FILES_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

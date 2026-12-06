#include <Application/PatternPresetSession.h>
#include <Canvas/PatternCapture.h>
#include <Canvas/PatternTiling.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated pattern workflow resources");
    Document source; source.extent = {2, 2};
    auto pixels = makeRasterLayer(2, 2, 0);
    pixels.pixels = {0xffff0000U, 0xff00ff00U, 0xff0000ffU, 0xffffffffU};
    source.assets.emplace_back(RasterAsset{"source", pixels});
    source.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"source"}});
    auto captured = capture_pattern({source, nullptr, nullptr, 0, 8, 64});
    check(captured && captured->tile.pixels == pixels.pixels, "capturing the pattern source failed");
    PatternPresetSessionState catalog{directory.path() / "patterns.json"};
    check(bool(execute_pattern_preset_session(catalog, {})), "loading an empty pattern catalog failed");
    PatternPresetSessionRequest save; save.operation = PatternPresetSessionOperation::define;
    save.expected_generation = catalog.generation; save.entry = {"tile", "Sample", std::move(captured->tile)};
    check(bool(execute_pattern_preset_session(catalog, save)), "saving the captured pattern failed");
    PatternPresetSessionState reopened{catalog.store};
    check(execute_pattern_preset_session(reopened, {}) && reopened.entries.size() == 1,
          "the captured pattern did not survive reopening");
    auto repeated = tile_pattern({reopened.entries[0].tile, {{0, 0}, {4, 3}}, nullptr, nullptr, 64});
    check(repeated && repeated->pixels.pixels == std::vector<std::uint32_t>{
              0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U,
              0xff0000ffU, 0xffffffffU, 0xff0000ffU, 0xffffffffU,
              0xffff0000U, 0xff00ff00U, 0xffff0000U, 0xff00ff00U},
          "the reloaded pattern did not produce the expected repeated image");
    check(std::get<RasterAsset>(source.assets.front()).pixels.pixels == pixels.pixels,
          "the capture, save or use modified its source image");
    std::cout << "PATTERN_PRESET_WORKFLOW_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

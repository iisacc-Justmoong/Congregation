#include <Application/BrushPresetRuntime.h>
#include <Application/BrushPresetSession.h>
#include <Canvas/SampledBrush.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
Document source(std::uint32_t color) {
    Document document; document.extent = {4, 4};
    document.assets.emplace_back(RasterAsset{"source", makeRasterLayer(4, 4, color)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"source"}});
    return document;
}
std::vector<std::uint32_t> stroke(const BrushPreset& preset) {
    const auto prepared = apply_sampled_brush_tip(BrushState{}, preset);
    check(bool(prepared), "the reloaded preset could not be applied");
    Document document; document.extent = {16, 16};
    document.assets.emplace_back(RasterAsset{"target", makeRasterLayer(16, 16, 0)});
    BitmapEditor editor(document, "target");
    BitmapBrush brush; brush.size = 8; brush.argb = 0xffa02010U;
    brush.pressureToOpacityEnabled = false; brush.engineState = *prepared;
    check(editor.setBrush(brush) && editor.beginStroke({8, 8}, 1) && editor.endStroke({8, 8}, 1),
          "painting with the reloaded preset failed");
    return editor.pixels()->pixels;
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated brush resources");
    auto black = source(0xff000000U), white = source(0xffffffffU);
    RasterMask selection{{4, 4}, std::vector<std::uint8_t>(16, 255)};
    BrushPreset base;
    auto dark_tip = capture_sampled_brush({black, &selection, nullptr, 0, base, "Dark", 2500, 64});
    auto light_tip = capture_sampled_brush({white, &selection, nullptr, 0, base, "Light", 2500, 64});
    check(dark_tip && light_tip, "capturing source composites failed");
    BrushPresetSessionState session{directory.path() / "brushes.json"};
    check(bool(execute_brush_preset_session(session, {})), "loading an empty catalog failed");
    BrushPresetSessionRequest save; save.operation = BrushPresetSessionOperation::define;
    save.expected_generation = session.generation; save.entry = {"dark", std::move(dark_tip->preset)};
    check(bool(execute_brush_preset_session(session, save)), "saving the dark brush failed");
    save.expected_generation = session.generation; save.entry = {"light", std::move(light_tip->preset)};
    check(bool(execute_brush_preset_session(session, save)), "saving the light brush failed");
    BrushPresetSessionState reopened{session.store};
    check(execute_brush_preset_session(reopened, {}) && reopened.entries.size() == 2,
          "saved brush presets did not survive a new session");
    const auto marked = stroke(reopened.entries[0].preset), empty = stroke(reopened.entries[1].preset);
    check(std::any_of(marked.begin(), marked.end(), [](auto pixel) { return pixel != 0; }) &&
          std::all_of(empty.begin(), empty.end(), [](auto pixel) { return pixel == 0; }),
          "capture, persistence and selection did not control actual paint coverage");
    std::cout << "BRUSH_PRESET_WORKFLOW_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

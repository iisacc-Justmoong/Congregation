#include <Canvas/SemanticSelection.h>
#include <iiSharedCanvas>
#include <iiVisualCodec/Vision.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// The test owns every pixel and document object; no user document, application
// window, model file, clipboard or operating-system selection is accessed.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
Document fixture() {
    Document result;
    result.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0);
    pixels.pixels = {0, 0xffff0000U, 0xff00ff00U, 0xffffffffU,
                     0xff0000ffU, 0x80abcdefU, 0, 0xff000000U};
    result.assets.emplace_back(RasterAsset{"image", std::move(pixels)});
    result.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"image"}});
    return result;
}
} // namespace

int main() try {
    const auto document = fixture();
    const auto* source = std::get_if<RasterAsset>(&document.assets.front());
    const auto original = source->pixels.pixels;
    const CanvasRegion active{{1, 0}, {2, 2}};
    auto captured = capture_semantic_selection({document, 0, active, 8, 64});
    check(captured && captured->region == active && captured->image.width == 2 &&
              captured->image.height == 2 && captured->image.rgba.size() == 16,
          "The active canvas was not captured as an owned image");
    check(captured->image.rgba[0] == 255 && captured->image.rgba[1] == 0 &&
              captured->image.rgba[2] == 0 && captured->image.rgba[3] == 255 &&
              captured->image.rgba[4] == 0 && captured->image.rgba[5] == 255 &&
              captured->image.rgba[6] == 0 && captured->image.rgba[7] == 255 &&
              captured->image.rgba[11] == 128 && captured->image.rgba[15] == 0,
          "Capture changed RGB channel order or source transparency");
    check(source->pixels.pixels == original, "Capture mutated the source document");
    check(!capture_semantic_selection({document, 1, active, 8, 64}) &&
              !capture_semantic_selection({document, 0, {{3, 0}, {2, 2}}, 8, 64}) &&
              !capture_semantic_selection({document, 0, active, 1, 64}) &&
              !capture_semantic_selection({document, 0, active, 8, 3}),
          "Invalid frame, region or capture limit was accepted");

    ii::visual::vision::Mask inferred{2, 2, {0, 128, 255, 0}};
    const CanvasRegion domain{{0, 0}, {4, 2}};
    auto dense = plan_semantic_mask({domain, active, inferred, false, 64});
    check(dense && dense->dense && !dense->tiled && dense->dense->extent == domain.extent &&
              dense->dense->alpha == std::vector<std::uint8_t>{0, 0, 128, 0, 0, 255, 0, 0},
          "The inferred mask was not mapped to document coordinates");
    const CanvasRegion huge{{-1000000, -1000000}, {2000000, 2000000}};
    const CanvasRegion small{{100, 200}, {2, 2}};
    auto sparse = plan_semantic_mask({huge, small, inferred, true, 64});
    check(sparse && sparse->tiled && !sparse->dense && sparse->tiled->domain() == huge &&
              sparse->tiled->coverage(101, 200) == 128 && sparse->tiled->coverage(100, 201) == 255 &&
              sparse->tiled->coverage(-5, -5) == 0,
          "A bounded inference result did not produce a sparse document mask");
    auto malformed = inferred; malformed.values.pop_back();
    auto empty = inferred; empty.values.assign(4, 0);
    check(!plan_semantic_mask({domain, active, malformed, false, 64}) &&
              !plan_semantic_mask({domain, active, empty, false, 64}) &&
              !plan_semantic_mask({domain, {{3, 0}, {2, 2}}, inferred, false, 64}) &&
              !plan_semantic_mask({domain, active, inferred, false, 3}),
          "An invalid, empty or out-of-budget inference result was accepted");
    check(inferred.values == std::vector<std::uint8_t>{0, 128, 255, 0},
          "Selection planning mutated the model output");
    std::cout << "SEMANTIC_SELECTION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

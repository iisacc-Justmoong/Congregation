#include <Application/SemanticInference.h>
#include <Application/SemanticModelResources.h>
#include <Canvas/SemanticSelection.h>
#include <iiSharedCanvas>

#include <cstdint>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
// A synthetic scene exercises the real local models without opening a user
// document or an application window. Every pixel is owned by this test.
Document fixture() {
    Document document; document.extent = {320, 320};
    auto pixels = makeRasterLayer(320, 320, 0);
    for (unsigned y = 0; y < 320; ++y) for (unsigned x = 0; x < 320; ++x) {
        const int dx = int(x) - 160, dy = int(y) - 177;
        std::uint32_t rgb = dx * dx + dy * dy < 54 * 54 ? 0x00d23019U :
            y < 160 ? ((35 + x % 11) << 16) | ((120 + y / 8) << 8) | 210 : 0x0023782dU;
        pixels.pixels[std::size_t(y) * 320 + x] = (x < 4 ? 0U : 0xff000000U) | rgb;
    }
    document.assets.emplace_back(RasterAsset{"scene", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"scene-layer", "Scene"}, StaticSource{"scene"}});
    return document;
}
double mean(const ii::visual::vision::Mask& mask, unsigned x0, unsigned y0, unsigned x1, unsigned y1) {
    std::uint64_t total = 0;
    for (unsigned y = y0; y < y1; ++y) for (unsigned x = x0; x < x1; ++x)
        total += mask.values[std::size_t(y) * mask.width + x];
    return double(total) / double((x1 - x0) * (y1 - y0));
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "Expected an explicit local model resource directory");
    auto resources = load_semantic_model_resources(argv[1], 16U * 1024U * 1024U);
    check(bool(resources), "The local model resources failed validation");
    const auto document = fixture();
    const auto before = std::get<RasterAsset>(document.assets.front()).pixels.pixels;
    const CanvasRegion region{{0, 0}, {320, 320}};
    auto snapshot = capture_semantic_selection({document, 0, region, 1024, 1024U * 1024U});
    check(bool(snapshot), "The visible synthetic frame could not be captured");
    auto subject = execute_semantic_inference({SemanticSelectionKind::subject, *snapshot, *resources, {}});
    auto sky = execute_semantic_inference({SemanticSelectionKind::sky, *snapshot, *resources, {}});
    check(subject && sky && subject->width == 320 && sky->height == 320 &&
              subject->values.size() == 320U * 320U && sky->values.size() == 320U * 320U,
          "Real subject or sky inference did not return a full canvas mask");
    for (unsigned y = 0; y < 320; ++y)
        for (unsigned x = 0; x < 4; ++x)
            check(subject->values[std::size_t(y) * 320 + x] == 0 &&
                  sky->values[std::size_t(y) * 320 + x] == 0,
                  "Inference selected a transparent source pixel");
    check(mean(*sky, 20, 25, 300, 75) > 192 && mean(*sky, 20, 245, 300, 295) < 64,
          "The sky model did not distinguish the synthetic sky from the ground");
    auto planned = plan_semantic_mask({region, region, *sky, false, 1024U * 1024U});
    check(planned && planned->dense && !planned->tiled,
          "The inferred sky could not be prepared as a document selection");
    auto bad_kind = execute_semantic_inference({static_cast<SemanticSelectionKind>(99), *snapshot, *resources, {}});
    check(!bad_kind && std::get<RasterAsset>(document.assets.front()).pixels.pixels == before,
          "An invalid model kind was accepted or inference mutated the document");
    std::cout << "SEMANTIC_INFERENCE_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

#include <Application/SemanticSelectionJob.h>
#include <Application/SemanticSelectionSnapshot.h>
#include <iiSharedCanvas>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent = {320, 320};
    auto pixels = makeRasterLayer(320, 320, 0);
    for (unsigned y = 0; y < 320; ++y) for (unsigned x = 0; x < 320; ++x) {
        const int dx = int(x) - 160, dy = int(y) - 177;
        const std::uint32_t rgb = dx * dx + dy * dy < 54 * 54 ? 0x00d23019U :
            y < 160 ? ((35 + x % 11) << 16) | ((120 + y / 8) << 8) | 210 : 0x0023782dU;
        pixels.pixels[std::size_t(y) * 320 + x] = (x < 4 ? 0U : 0xff000000U) | rgb;
    }
    doc.assets.emplace_back(RasterAsset{"scene", std::move(pixels)});
    doc.layers.emplace_back(StaticBitmapLayer{{"scene-layer", "Scene"}, StaticSource{"scene"}});
    return doc;
}
double mean(const iiSharedCanvas::RasterMask& mask, unsigned y0, unsigned y1) {
    std::uint64_t total = 0;
    for (unsigned y = y0; y < y1; ++y)
        for (unsigned x = 20; x < 300; ++x) total += mask.alpha[std::size_t(y) * 320 + x];
    return double(total) / double((y1 - y0) * 280);
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "An absolute model resource directory is required");
    const auto resources = std::filesystem::absolute(argv[1]);
    auto doc = fixture();
    const auto source = std::get<RasterAsset>(doc.assets.front()).pixels.pixels;
    const CanvasRegion region{{0, 0}, {320, 320}};
    ii::visual::vision::Limits limits;
    auto snapshot = prepare_semantic_selection_snapshot({doc, 0, region, limits.image.dimension,
        limits.image.pixel_bytes / 4, limits.image.pixel_bytes});
    check(bool(snapshot), "Cannot detach the scene");
    auto result = execute_semantic_selection_job({SemanticSelectionKind::sky, *snapshot, resources, false, limits, {}});
    check(result && result->dense && !result->tiled && result->dense->alpha.size() == 320U * 320U,
          "The complete local selection job failed");
    const auto& alpha = result->dense->alpha;
    check(alpha[0] == 0 && mean(*result->dense, 25, 75) > 192 && mean(*result->dense, 245, 295) < 64,
          "The job did not preserve transparency or distinguish sky from ground");
    auto invalid = limits; invalid.model_bytes = 1;
    check(!execute_semantic_selection_job({SemanticSelectionKind::sky, *snapshot, resources, false, invalid, {}}) &&
          !execute_semantic_selection_job({SemanticSelectionKind::sky, *snapshot, resources / "missing", false, limits, {}}) &&
          !execute_semantic_selection_job({static_cast<SemanticSelectionKind>(99), *snapshot, resources, false, limits, {}}),
          "An invalid model, kind or budget was accepted");
    check(std::get<RasterAsset>(doc.assets.front()).pixels.pixels == source,
          "The selection job modified the source document");
    std::cout << "SEMANTIC_SELECTION_JOB_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

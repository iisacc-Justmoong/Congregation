#include <Application/SemanticSelectionSnapshot.h>
#include <Canvas/Artwork.h>
#include <Canvas/SemanticSelection.h>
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
Document fixture() {
    Document doc; doc.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0xff123456U);
    doc.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    return doc;
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "An isolated test resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "Cannot create isolated workflow resources");
    auto source = fixture();
    const CanvasRegion region{{1, 0}, {2, 2}};
    auto snapshot = prepare_semantic_selection_snapshot({source, 0, region, 8, 64, 1024U * 1024U});
    check(bool(snapshot), "Cannot detach a bounded selection snapshot");
    std::get<RasterAsset>(source.assets.front()).pixels.pixels[1] = 0xffabcdefU;
    auto captured = capture_semantic_selection({snapshot->document, snapshot->frame, snapshot->region, 8, 64});
    check(captured && captured->image.rgba[0] == 0x12 && captured->image.rgba[1] == 0x34 &&
          captured->image.rgba[2] == 0x56, "The snapshot retained mutable source pixels");
    check(!prepare_semantic_selection_snapshot({source, 1, region, 8, 64, 1024U * 1024U}) &&
          !prepare_semantic_selection_snapshot({source, 0, {{3, 0}, {2, 2}}, 8, 64, 1024U * 1024U}) &&
          !prepare_semantic_selection_snapshot({source, 0, region, 1, 64, 1024U * 1024U}) &&
          !prepare_semantic_selection_snapshot({source, 0, region, 8, 3, 1024U * 1024U}) &&
          !prepare_semantic_selection_snapshot({source, 0, region, 8, 64, 1}),
          "An invalid snapshot frame, region or limit was accepted");

    Artwork art(directory.path());
    check(art.replace(fixture()), "Cannot open the isolated artwork fixture");
    check(art.apply_selection_mask(RasterMask{{4, 2}, {255, 0, 0, 0, 0, 0, 0, 0}}),
          "Cannot prepare an existing selection");
    const auto previous = art.selection_mask_handle();
    const auto revision = art.revision();
    ii::visual::vision::Mask inference{2, 2, {0, 128, 255, 0}};
    auto planned = plan_semantic_mask({{{0, 0}, {4, 2}}, region, inference, false, 64});
    check(planned && planned->dense && art.apply_selection_mask(std::move(*planned->dense)),
          "Cannot apply an inferred selection");
    const auto applied = art.selection_mask_handle();
    check(applied && applied->alpha == std::vector<std::uint8_t>{0, 0, 128, 0, 0, 255, 0, 0} &&
          art.revision() == revision, "Semantic selection changed the document or used incorrect coordinates");
    check(art.undo() && art.selection_mask_handle() == previous && art.revision() == revision,
          "Selection undo did not restore the previous selection");
    check(art.redo() && art.selection_mask_handle() == applied && art.revision() == revision,
          "Selection redo did not restore the inferred selection");
    std::cout << "SEMANTIC_SELECTION_WORKFLOW_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

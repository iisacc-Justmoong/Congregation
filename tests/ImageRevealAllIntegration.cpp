#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Abort on the first externally visible violation so failure cannot be hidden
// by a later edit. Each fixture owns its source and is serialized by this test.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Frame zero, frame one and a hidden layer extend in different directions.
// Fully transparent pixels, including hidden RGB, must not enlarge the canvas.
Document outside_fixture() {
    Document document; document.extent = {2, 2}; document.timeline.frameCount = 2;
    auto first = makeRasterLayer(2, 2, 0); first.pixels = {0, 0x00112233U, 0xffff0000U, 0};
    auto second = makeRasterLayer(2, 2, 0); second.pixels[1] = 0xff00ff00U;
    auto hidden = makeRasterLayer(2, 2, 0); hidden.pixels[0] = 0xff0000ffU;
    document.assets.emplace_back(RasterAsset{"first", std::move(first)});
    document.assets.emplace_back(RasterAsset{"second", std::move(second)});
    document.assets.emplace_back(RasterAsset{"hidden", std::move(hidden)});
    LayerProperties animated{"animated", "Animated"};
    animated.transform.translationX = -2; animated.transform.translationY = -1;
    DynamicBitmapContent frames; frames.frameIndices = {0, 1};
    document.layers.emplace_back(DynamicBitmapLayer{animated, std::move(frames)});
    LayerProperties concealed{"concealed", "Concealed"};
    concealed.visible = false; concealed.transform.translationX = 4; concealed.transform.translationY = 2;
    document.layers.emplace_back(StaticBitmapLayer{concealed, StaticSource{"hidden"}});
    document.frames = {{0, {{"animated", "first"}}}, {1, {{"animated", "second"}}}};
    return document;
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create reveal-all test resources");
    Artwork artwork(directory.path());
    RasterMask mask{{2, 2}, {255, 128, 0, 0}};
    check(artwork.replace(outside_fixture()) && artwork.select("animated") &&
          artwork.apply_selection_mask(std::move(mask)), "cannot prepare reveal-all fixture");
    const auto path = directory.path() / "original.iisc";
    check(artwork.save(path), "cannot save reveal-all fixture");
    const auto bytes = iiFileProvider::native::File::read(path);
    const auto before = artwork.snapshot(); const auto selection = artwork.selection_mask_handle();
    check(artwork.reveal_all(), "reveal all failed");
    check(artwork.document().extent == CanvasExtent{7, 4} && artwork.selected() == "animated" &&
          !layerProperties(artwork.document().layers[1]).visible,
          "reveal all omitted an animation frame or hidden layer");
    const auto after_selection = artwork.selection_mask_handle();
    check(after_selection && after_selection->extent == CanvasExtent{7, 4} &&
          after_selection->alpha == std::vector<std::uint8_t>({
              0,0,0,0,0,0,0, 0,0,255,128,0,0,0, 0,0,0,0,0,0,0, 0,0,0,0,0,0,0}),
          "reveal all moved or expanded the selected pixels incorrectly");
    check(iiFileProvider::native::File::read(path) == bytes, "reveal all changed the saved source");
    const auto after = artwork.snapshot(); const auto revision = artwork.revision();
    check(artwork.reveal_all() && artwork.snapshot() == after && artwork.revision() == revision,
          "a no-op reveal all changed the document");
    check(artwork.undo() && artwork.snapshot() == before && artwork.selection_mask_handle() == selection &&
          artwork.redo() && artwork.snapshot() == after && artwork.selection_mask_handle() == after_selection,
          "reveal all was not one reversible transaction");

    auto locked_document = outside_fixture();
    locked_document.relations.locks.setLayer("animated", LayerLock::Transform);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_document)), "cannot prepare locked fixture");
    const auto locked_before = locked.snapshot(); const auto locked_revision = locked.revision();
    check(!locked.reveal_all() && locked.snapshot() == locked_before &&
          locked.revision() == locked_revision && !locked.can_undo(),
          "reveal all changed a transform-locked document");

    Document transparent; transparent.extent = {2, 2};
    transparent.assets.emplace_back(RasterAsset{"clear", makeRasterLayer(3, 3, 0x00112233U)});
    LayerProperties clear{"clear-layer", "Clear"}; clear.transform.translationX = -100;
    transparent.layers.emplace_back(StaticBitmapLayer{clear, StaticSource{"clear"}});
    Artwork empty(directory.path()); check(empty.replace(std::move(transparent)), "cannot prepare transparent fixture");
    const auto empty_revision = empty.revision();
    check(empty.reveal_all() && empty.document().extent == CanvasExtent{2, 2} &&
          empty.revision() == empty_revision && !empty.can_undo(),
          "transparent hidden RGB changed the canvas or history");

    Document rotated_document; rotated_document.extent = {2, 2};
    rotated_document.assets.emplace_back(RasterAsset{"rotated", makeRasterLayer(1, 2, 0xff8899aaU)});
    LayerProperties rotated_layer{"rotated-layer", "Rotated"};
    rotated_layer.transform = {0, 1, -1, 0, 0, 0};
    rotated_document.layers.emplace_back(StaticBitmapLayer{rotated_layer, StaticSource{"rotated"}});
    Artwork rotated(directory.path()); check(rotated.replace(std::move(rotated_document)), "cannot prepare rotated fixture");
    const auto rotated_before = rotated.snapshot();
    check(rotated.reveal_all() && rotated.document().extent == CanvasExtent{4, 2} &&
          rotated.undo() && rotated.snapshot() == rotated_before,
          "reveal all lost a rotated layer's corners or its undo state");

    Document tiled_document; tiled_document.extent = {2, 2};
    auto tile = makeRasterLayer(256, 256, 0); tile.pixels[255] = 0xff123456U;
    tiled_document.assets.emplace_back(ChunkedRasterAsset{"tiles", {{-1, 0, std::move(tile)}}});
    tiled_document.layers.emplace_back(StaticBitmapLayer{{"tile-layer", "Tile"}, StaticSource{"tiles"}});
    Artwork tiled(directory.path()); check(tiled.replace(std::move(tiled_document)), "cannot prepare tiled fixture");
    check(tiled.reveal_all() && tiled.document().extent == CanvasExtent{3, 2},
          "reveal all used the tile footprint instead of its nontransparent pixels");

    Document background_document; background_document.extent = {2, 2};
    VectorPath background; background.commands = {MoveTo{{0, 0}}, LineTo{{2, 0}}, LineTo{{2, 2}},
                                                      LineTo{{0, 2}}, ClosePath{}};
    background.fill = SolidPaint{0xffffffffU};
    background_document.assets.emplace_back(VectorAsset{"background", {2, 2}, {background}});
    background_document.layers.emplace_back(StaticVectorLayer{{"background-layer", "Background"}, StaticSource{"background"}});
    background_document.assets.emplace_back(RasterAsset{"outside", makeRasterLayer(1, 1, 0xff000000U)});
    LayerProperties offset{"outside-layer", "Outside"}; offset.transform.translationX = -1;
    background_document.layers.emplace_back(StaticBitmapLayer{offset, StaticSource{"outside"}});
    Artwork with_background(directory.path());
    check(with_background.replace(std::move(background_document)) && with_background.reveal_all() &&
          with_background.document().extent == CanvasExtent{3, 2},
          "reveal all did not preserve the normal canvas background");
    const auto background_after = with_background.snapshot(); const auto background_revision = with_background.revision();
    check(with_background.reveal_all() && with_background.snapshot() == background_after &&
          with_background.revision() == background_revision,
          "a shifted background made a repeated reveal-all operation fail");
    std::cout << "IMAGE_REVEAL_ALL_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

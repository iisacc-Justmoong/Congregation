#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

// Each test owns its complete document; two layers share the same shape to
// detect accidental source mutation or premature asset removal.
Document fixture() {
    Document document; document.extent = {8, 8};
    VectorPath path;
    path.commands = {MoveTo{{1, 1}}, iiSharedCanvas::LineTo{{3, 1}}, iiSharedCanvas::LineTo{{3, 3}}, iiSharedCanvas::LineTo{{1, 3}}, ClosePath{}};
    path.fill = SolidPaint{0xff3060a0};
    document.assets.emplace_back(VectorAsset{"shared", {4, 4}, {std::move(path)}});
    auto coverage = makeRasterLayer(4, 4, 0);
    coverage.pixels[1 * 4 + 1] = 0x80ffffff;
    coverage.pixels[1 * 4 + 2] = 0xffffffff;
    document.assets.emplace_back(RasterAsset{"mask", std::move(coverage)});
    StaticVectorLayer first{{"first", "First"}, StaticSource{"shared"}};
    first.properties.transform.m11 = 2; first.properties.transform.m22 = 2;
    LayerMask mask; mask.assetId = "mask"; mask.channel = MaskChannel::Alpha;
    mask.linkedToLayer = true; mask.outsideCoverage = 0;
    first.properties.appearance.rasterMask = mask;
    document.layers.emplace_back(std::move(first));
    StaticVectorLayer second{{"second", "Second"}, StaticSource{"shared"}};
    second.properties.visible = false;
    document.layers.emplace_back(std::move(second));
    return document;
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    require(temporary.isValid(), "Cannot allocate isolated resources");
    Artwork art(temporary.path());
    require(art.replace(fixture()) && art.select("first"), "Cannot prepare the vector fixture");
    RasterMask selected{{8, 8}, std::vector<std::uint8_t>(64, 0)};
    selected.alpha[2 * 8 + 2] = 255;
    require(art.apply_selection_mask(std::move(selected)), "Cannot prepare a selection");
    const auto selection = art.selection_mask_handle();
    const auto before = art.snapshot();
    const auto rendered_before = renderFrame(art.document(), 0);
    require(rendered_before.ok() && art.rasterize_selected_shapes(), "Cannot rasterize the selected shape");
    const auto* first = findLayer(art.document(), "first");
    require(first && std::holds_alternative<StaticBitmapLayer>(*first) &&
            findVectorAsset(art.document(), "shared") && art.selection_mask_handle() == selection,
            "Rasterization changed shared vector content or the selection");
    const auto rendered_after = renderFrame(art.document(), 0);
    require(rendered_after.ok() && rendered_after.pixels.pixels == rendered_before.pixels.pixels,
            "Rasterization moved the scaled shape or its linked mask");
    const auto after = art.snapshot();
    require(art.undo() && art.snapshot() == before && art.can_redo(), "Rasterization was not undoable");
    require(art.select_layer_mask("first") && !art.rasterize_selected_shapes() && art.can_redo(),
            "A rejected mask target discarded redo history");
    require(art.select("first") && art.redo() && art.snapshot() == after,
            "Rasterization was not redoable after a rejected request");

    auto rotated_document = fixture();
    auto& transform = layerProperties(rotated_document.layers[0]).transform;
    transform.m11 = 0; transform.m12 = 1; transform.m21 = -1; transform.m22 = 0;
    transform.translationX = 6;
    Artwork rotated(temporary.path());
    require(rotated.replace(std::move(rotated_document)) && rotated.select("first"),
            "Cannot prepare the rotated fixture");
    const auto rotated_before = renderFrame(rotated.document(), 0);
    require(rotated_before.ok() && rotated.rasterize_selected_shapes(), "Cannot rasterize a rotated shape");
    const auto rotated_after = renderFrame(rotated.document(), 0);
    require(rotated_after.ok() && rotated_after.pixels.pixels == rotated_before.pixels.pixels,
            "Rasterization moved a rotated shape or its linked mask");

    auto board_document = fixture();
    Artboard board; board.id = "board"; board.name = "Board"; board.region = {{0, 0}, {8, 8}};
    AffineTransform board_transform;
    board_transform.m11 = 0; board_transform.m12 = 1; board_transform.m21 = -1;
    board_transform.m22 = 0; board_transform.translationX = 8;
    board.geometry = ArtboardGeometry{{8, 8}, board_transform};
    board_document.artboards.push_back(board);
    layerProperties(board_document.layers[0]).artboardId = "board";
    Artwork on_board(temporary.path());
    require(on_board.replace(std::move(board_document)) && on_board.select("first"),
            "Cannot prepare the artboard fixture");
    const auto board_before = renderFrame(on_board.document(), 0);
    require(board_before.ok() && on_board.rasterize_selected_shapes(), "Cannot rasterize an artboard shape");
    const auto board_after = renderFrame(on_board.document(), 0);
    require(board_after.ok() && board_after.pixels.pixels == board_before.pixels.pixels &&
            layerProperties(*findLayer(on_board.document(), "first")).artboardId == std::optional<std::string>{"board"},
            "Rasterization changed artboard placement, mask or ownership");

    Artwork batch(temporary.path());
    require(batch.replace(fixture()) && batch.select_layers({"first", "second"}, "first"),
            "Cannot prepare the batch fixture");
    const auto batch_before = batch.snapshot();
    require(batch.rasterize_selected_shapes(), "Cannot rasterize both selected shapes");
    require(std::holds_alternative<StaticBitmapLayer>(*findLayer(batch.document(), "first")) &&
            std::holds_alternative<StaticBitmapLayer>(*findLayer(batch.document(), "second")) &&
            !findVectorAsset(batch.document(), "shared") &&
            batch.selected_layers() == std::vector<std::string>{"first", "second"},
            "Batch rasterization changed the layer selection or retained an unused vector asset");
    require(batch.undo() && batch.snapshot() == batch_before, "Batch rasterization was not atomic");

    auto locked = fixture();
    require(locked.relations.locks.setLayer("second", LayerLock::All), "Cannot lock the fixture layer");
    Artwork rejected(temporary.path());
    require(rejected.replace(std::move(locked)) && rejected.select_layers({"first", "second"}, "first"),
            "Cannot prepare the locked fixture");
    const auto locked_before = rejected.snapshot();
    require(!rejected.rasterize_selected_shapes() && rejected.snapshot() == locked_before,
            "A locked member allowed a partial rasterization");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

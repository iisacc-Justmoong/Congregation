#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
Document blank() {
    Document document;
    document.extent = {4, 4};
    document.assets.emplace_back(RasterAsset{"empty", makeRasterLayer(4, 4, 0)});
    document.layers.emplace_back(StaticBitmapLayer{{"base", "Base"}, StaticSource{"empty"}});
    return document;
}
RasterMask selection() {
    RasterMask mask{{4, 4}, std::vector<std::uint8_t>(16, 0)};
    mask.alpha[0] = 255;
    mask.alpha[1] = 128;
    return mask;
}
}

// The document owner supplies all data. Each operation creates one editable
// mask and layer, leaves the input and selection alone, and can be replayed.
int main(int argc, char** argv) try {
    check(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(), "Cannot create test resources");
    for (const auto mode : {PasteSpecialMode::into_selection, PasteSpecialMode::outside_selection}) {
        Artwork art(temporary.path());
        check(art.replace(blank()) && art.apply_selection_mask(selection()), "Cannot prepare selection");
        const auto before = art.snapshot();
        const auto selected = art.selection_mask_handle();
        const auto source = makeRasterLayer(4, 4, 0xffff0000U);
        check(art.paste_special_pixels(source, "Pasted", {0, 0}, mode), "Paste special failed");
        const auto* layer = findLayer(art.document(), art.selected());
        check(layer && layerProperties(*layer).appearance.rasterMask &&
              art.selection_mask_handle() == selected && source.pixels[0] == 0xffff0000U,
              "The new layer lost its editable mask or changed its borrowed inputs");
        const auto rendered = renderFrame(art.document(), 0);
        const auto alpha = [&](std::size_t index) { return rendered.pixels.pixels[index] >> 24; };
        check(rendered.ok() &&
              (mode == PasteSpecialMode::into_selection
                   ? alpha(0) == 255 && alpha(1) == 128 && alpha(2) == 0
                   : alpha(0) == 0 && alpha(1) == 127 && alpha(2) == 255),
              "Paste mask did not preserve partial selection and inversion");
        const auto after = art.snapshot();
        check(art.translate_selected_layers(1, 0), "Cannot move the pasted contents");
        const auto moved = renderFrame(art.document(), 0);
        check(moved.ok() && (moved.pixels.pixels[1] >> 24) ==
              (mode == PasteSpecialMode::into_selection ? 128U : 127U),
              "Moving pasted contents also moved the destination selection mask");
        check(art.undo() && art.snapshot() == after, "Moving the pasted contents did not undo");
        check(before != after && art.undo() && art.snapshot() == before &&
              art.redo() && art.snapshot() == after, "Paste special is not one undoable edit");
        const auto encoded = encodeIisc(art.document());
        const auto decoded = encoded.ok() ? decodeIisc(encoded.bytes) : IiscDecodeResult{};
        const auto* restored = decoded.ok() ? findLayer(decoded.document, art.selected()) : nullptr;
        check(restored && layerProperties(*restored).appearance.rasterMask,
              "The editable paste mask did not survive serialization");
    }
    Artwork invalid(temporary.path());
    check(invalid.replace(blank()), "Cannot prepare failure fixture");
    const auto before = invalid.snapshot();
    check(!invalid.paste_special_pixels(makeRasterLayer(4,4,0xffffffffU), "Pasted", {0,0},
                                        PasteSpecialMode::into_selection) && invalid.snapshot() == before,
          "Paste Into without a selection changed the document");
    check(!invalid.paste_special_pixels(makeRasterLayer(4,4,0xffffffffU), "Pasted",
                                        {std::numeric_limits<double>::quiet_NaN(),0}, PasteSpecialMode::in_place) &&
          invalid.snapshot() == before, "An invalid destination changed the document");
    // A rotated artboard must not rotate the caller's document-space image or
    // its independent selection mask. The caller supplies document coordinates.
    auto rotated_document = blank();
    Artboard board{"board", "Board", {{0, 0}, {4, 4}}, 0, true};
    AffineTransform transform;
    transform.m11 = 0; transform.m12 = 1; transform.m21 = -1; transform.m22 = 0;
    transform.translationX = 4;
    board.geometry = ArtboardGeometry{{4, 4}, transform};
    rotated_document.artboards.push_back(board);
    std::get<StaticBitmapLayer>(rotated_document.layers[0]).properties.artboardId = "board";
    Artwork rotated(temporary.path());
    check(rotated.replace(std::move(rotated_document)) && rotated.select("base") &&
          rotated.apply_selection_mask(selection()), "Cannot prepare a rotated artboard selection");
    check(rotated.paste_special_pixels(makeRasterLayer(4,4,0xffff0000U), "Pasted", {0,0},
                                       PasteSpecialMode::into_selection), "Cannot paste on a rotated artboard");
    const auto* rotated_layer = findLayer(rotated.document(), rotated.selected());
    check(rotated_layer, "The pasted artboard layer is missing");
    const auto sample = sampleLayerAt(rotated.document(), *rotated_layer, 0).transform;
    check(sample.m11 == 1 && sample.m12 == 0 && sample.m21 == 0 && sample.m22 == 1 &&
          sample.translationX == 0 && sample.translationY == 0,
          "The artboard changed the pasted image's document-space position");
    const auto board_pixels = renderFrame(rotated.document(), 0);
    check(board_pixels.ok() && (board_pixels.pixels.pixels[0] >> 24) == 255 &&
          (board_pixels.pixels.pixels[1] >> 24) == 128 && (board_pixels.pixels.pixels[2] >> 24) == 0,
          "The artboard changed the pasted mask's document-space selection");
    std::cout << "PASTE_SPECIAL_ARTWORK_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

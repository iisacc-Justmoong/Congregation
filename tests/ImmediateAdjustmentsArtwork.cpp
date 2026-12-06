#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent = {4, 1}; doc.timeline.frameCount = 2;
    auto bitmap = makeRasterLayer(4, 1, 0);
    bitmap.pixels = {0xff804020U, 0x80804020U, 0x00804020U, 0xff336699U};
    doc.assets.emplace_back(RasterAsset{"shared", std::move(bitmap)});
    doc.layers.emplace_back(StaticBitmapLayer{{"other", "Other"}, StaticSource{"shared"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"shared"}});
    return doc;
}
const RasterLayer& pixels(const Document& doc, const char* id, FrameIndex frame) {
    const auto* layer = findLayer(doc, id);
    const auto* asset = layer ? resolveAssetAt(doc, *layer, frame) : nullptr;
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) throw std::runtime_error("A frame bitmap is unavailable");
    return bitmap->pixels;
}
}

// These fixtures and results are caller-owned. No OS clipboard, app, GUI or
// external service is involved in either the test or the editing operation.
int main(int argc, char** argv) try {
    if (argc == 4 && std::string_view(argv[1]) == "--fixture") {
        Artwork art(argv[2]);
        check(art.replace(fixture()) && art.select("paint") && art.save(argv[3]), "Cannot create an agent fixture");
        return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "--inspect") {
        const auto bytes = iiFileProvider::native::File::read(argv[2]);
        const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        check(decoded.ok(), "Cannot decode an agent result");
        const auto first = pixels(decoded.document, "paint", 0).pixels[0];
        const auto mode = std::string_view(argv[3]);
        check((mode == "invert" && first == 0xff7fbfdfU) ||
              (mode == "desaturate" && first == 0xff505050U), "The agent result has the wrong color");
        check(pixels(decoded.document, "paint", 1).pixels[0] == 0xff804020U &&
              pixels(decoded.document, "other", 0).pixels[0] == 0xff804020U,
              "The agent changed another frame or shared layer");
        return 0;
    }
    check(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(), "Cannot create test resources");
    for (const auto operation : {ImmediateRasterFilter::invert, ImmediateRasterFilter::desaturate}) {
        for (const bool alpha_locked : {false, true}) {
            auto doc = fixture();
            if (alpha_locked) doc.relations.locks.setLayer("paint", LayerLock::Transparency);
            Artwork art(temporary.path());
            check(art.replace(std::move(doc)) && art.select("paint") &&
                  art.apply_selection_mask(RasterMask{{4,1}, {255,128,255,0}}), "Cannot prepare an adjustment");
            const auto before = art.snapshot(); const auto selection = art.selection_mask_handle();
            check(art.apply_immediate_filter(operation, 0), "The adjustment failed");
            const auto& out = pixels(art.document(), "paint", 0).pixels;
            const bool invert = operation == ImmediateRasterFilter::invert;
            check(out == (invert ? std::vector<std::uint32_t>{0xff7fbfdfU,0x807f8080U,0x00804020U,0xff336699U}
                                 : std::vector<std::uint32_t>{0xff505050U,0x80684838U,0x00804020U,0xff336699U}),
                  "The adjustment changed colors, alpha, partial coverage or hidden pixels incorrectly");
            check(pixels(art.document(), "paint", 1).pixels == pixels(fixture(), "paint", 0).pixels &&
                  pixels(art.document(), "other", 0).pixels == pixels(fixture(), "other", 0).pixels &&
                  art.selection_mask_handle() == selection, "Another frame, shared layer or selection changed");
            const auto after = art.snapshot();
            check(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after,
                  "The adjustment was not one reversible edit");
            const auto stable = art.snapshot();
            check(!art.apply_immediate_filter(operation, 2) && art.snapshot() == stable,
                  "An invalid frame changed the document");
        }
    }
    auto locked = fixture(); locked.relations.locks.setLayer("paint", LayerLock::Pixels);
    Artwork denied(temporary.path());
    check(denied.replace(std::move(locked)) && denied.select("paint"), "Cannot prepare a locked layer");
    const auto before = denied.snapshot();
    check(!denied.apply_immediate_filter(ImmediateRasterFilter::invert, 0) && denied.snapshot() == before,
          "The adjustment ignored the pixel lock");
    Document wide; wide.extent = {1028, 1};
    wide.assets.emplace_back(RasterAsset{"wide", makeRasterLayer(1028, 1, 0xff804020U)});
    wide.layers.emplace_back(StaticBitmapLayer{{"wide", "Wide"}, StaticSource{"wide"}});
    Artwork tiled(temporary.path());
    check(tiled.replace(std::move(wide)) && tiled.apply_immediate_filter(ImmediateRasterFilter::invert, 0),
          "Cannot adjust a multi-tile image");
    const auto& out = pixels(tiled.document(), "wide", 0).pixels;
    for (auto i : {0, 510, 511, 512, 513, 1023, 1024, 1027})
        check(out[std::size_t(i)] == 0xff7fbfdfU, "A tile boundary changed the result");
    std::cout << "IMMEDIATE_ADJUSTMENTS_ARTWORK_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

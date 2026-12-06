#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// Report the first externally observable violation in an isolated document.
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent = {4, 2};
    doc.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(4, 2, 0xffaabbccU)});
    doc.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"pixels"}});
    return doc;
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "an isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create pixel aspect fixture");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("layer") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}), "cannot create document");
    const auto before = art.snapshot(); const auto selection = art.selection_mask_handle();
    const auto before_revision = art.revision();
    int geometry_changes = 0;
    art.document_changed = [&](const auto& change) { if (change.geometry) ++geometry_changes; };
    check(!art.set_pixel_aspect_ratio({0, 1}) && !art.set_pixel_aspect_ratio({1, 0}) &&
          art.snapshot() == before && art.revision() == before_revision,
          "invalid pixel aspect ratio changed the document");
    check(art.set_pixel_aspect_ratio({2, 1}) && art.document().pixelAspectRatio == DocumentPixelAspectRatio{2, 1} &&
          art.selection_mask_handle() == selection && geometry_changes == 1,
          "pixel aspect edit changed selection or omitted its geometry notification");
    const auto after = art.snapshot(); const auto changed_revision = art.revision();
    check(art.set_pixel_aspect_ratio({2, 1}) && art.revision() == changed_revision && geometry_changes == 1,
          "repeating a ratio changed history or geometry");
    check(art.undo() && art.snapshot() == before && art.selection_mask_handle() == selection &&
          art.redo() && art.snapshot() == after && geometry_changes == 3,
          "pixel aspect ratio did not undo and redo as one geometry edit");
    const auto path = directory.path() / "aspect.iisc";
    check(art.save(path), "cannot save ratio fixture");
    Document reopened;
    check(DocumentFile::readSnapshot(path_text(path), reopened).ok() &&
          reopened.pixelAspectRatio == DocumentPixelAspectRatio{2, 1},
          "the saved document did not retain its exact rational ratio");
    std::cout << "PIXEL_ASPECT_METADATA_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

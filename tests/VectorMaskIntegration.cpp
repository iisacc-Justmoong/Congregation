#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Report one observable contract violation without modifying the fixture.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// An opaque layer makes a hidden vector mask distinguishable in the renderer.
Document fixture() {
    Document document; document.extent = {2, 1}; document.timeline.frameCount = 2;
    auto pixels = makeRasterLayer(2, 1, 0); pixels.pixels = {0xffff0000U, 0xff0000ffU};
    document.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"pixels"}});
    return document;
}

// Sample the composited alpha so the test checks mask behavior, not merely
// the representation chosen for the vector asset.
std::uint32_t pixel(const Artwork& artwork, std::size_t index, FrameIndex frame = 0) {
    const auto rendered = renderFrame(artwork.document(), frame);
    if (!rendered.ok() || rendered.pixels.pixels.size() <= index)
        throw std::runtime_error("cannot render vector-mask fixture");
    return rendered.pixels.pixels[index];
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create vector mask test resources");
    Artwork artwork(directory.path());
    check(artwork.replace(fixture()) && artwork.apply_selection_mask(RasterMask{{2, 1}, {255, 128}}),
          "cannot create vector mask fixture");
    const auto path = directory.path() / "vector-mask-source.iisc";
    check(artwork.save(path), "cannot save vector mask fixture");
    const auto source = iiFileProvider::native::File::read(path);
    const auto before = artwork.snapshot(); const auto selection = artwork.selection_mask_handle();
    const auto before_revision = artwork.revision();
    check(!artwork.create_vector_mask(VectorMaskInitialization::hide_all, "pixels") &&
          artwork.snapshot() == before && artwork.revision() == before_revision,
          "vector mask accepted a duplicate explicit asset ID");
    check(artwork.create_vector_mask(VectorMaskInitialization::hide_all, "hidden-vector"), "cannot create hidden vector mask");
    const auto& hidden_mask = layerProperties(*findLayer(artwork.document(), "paint")).appearance.vectorMask;
    check(hidden_mask && findAsset(artwork.document(), hidden_mask->assetId) &&
          std::holds_alternative<VectorAsset>(*findAsset(artwork.document(), hidden_mask->assetId)) &&
          pixel(artwork, 0) == 0 && pixel(artwork, 1) == 0 && pixel(artwork, 0, 1) == 0 &&
          artwork.selection_mask_handle() == selection,
          "hidden vector mask changed ownership or did not hide content");
    const auto hidden = artwork.snapshot();
    check(!artwork.create_vector_mask(VectorMaskInitialization::reveal_all, "second-vector") && artwork.snapshot() == hidden,
          "creating a second vector mask replaced the existing one");
    check(artwork.undo() && artwork.snapshot() == before && artwork.selection_mask_handle() == selection &&
          artwork.redo() && artwork.snapshot() == hidden,
          "creating a vector mask was not one reversible edit");
    check(artwork.set_vector_mask_enabled(false) && pixel(artwork, 0) == 0xffff0000U &&
          pixel(artwork, 1) == 0xff0000ffU, "disabling a vector mask did not restore the layer");
    const auto disabled_revision = artwork.revision();
    check(artwork.set_vector_mask_enabled(false) && artwork.revision() == disabled_revision,
          "repeating a vector mask toggle changed the revision");
    check(artwork.set_vector_mask_enabled(true) && pixel(artwork, 0) == 0,
          "enabling a vector mask did not restore the coverage");
    check(artwork.remove_vector_mask() && pixel(artwork, 0) == 0xffff0000U &&
          artwork.undo() && pixel(artwork, 0) == 0, "vector mask removal was not reversible");
    check(iiFileProvider::native::File::read(path) == source, "vector mask modified the saved source");

    Artwork revealed(directory.path());
    check(revealed.replace(fixture()) && revealed.create_vector_mask(VectorMaskInitialization::reveal_all, "revealed-vector") &&
          pixel(revealed, 0) == 0xffff0000U && pixel(revealed, 1) == 0xff0000ffU &&
          pixel(revealed, 1, 1) == 0xff0000ffU,
          "reveal-all vector mask changed the original layer pixels");
    const auto saved = directory.path() / "vector-mask.iisc";
    check(revealed.save(saved), "cannot save vector mask");
    Artwork reopened(directory.path());
    check(reopened.open(saved) && pixel(reopened, 0) == 0xffff0000U &&
          layerProperties(*findLayer(reopened.document(), "paint")).appearance.vectorMask,
          "vector mask did not survive save and reopen");

    auto shared = fixture();
    shared.assets.emplace_back(VectorAsset{"shared-mask", {1, 1}, {}});
    LayerMask mask; mask.assetId = "shared-mask"; mask.outsideCoverage = 0;
    layerProperties(shared.layers[0]).appearance.vectorMask = mask;
    LayerProperties other{"other", "Other"}; other.appearance.vectorMask = mask;
    shared.layers.emplace_back(StaticBitmapLayer{other, StaticSource{"pixels"}});
    Artwork shared_art(directory.path());
    check(shared_art.replace(std::move(shared)) && shared_art.select("paint") && shared_art.remove_vector_mask() &&
          findAsset(shared_art.document(), "shared-mask") &&
          layerProperties(*findLayer(shared_art.document(), "other")).appearance.vectorMask,
          "removing a shared vector mask discarded another layer's asset");

    auto locked_document = fixture(); locked_document.relations.locks.setLayer("paint", LayerLock::Structure);
    Artwork locked(directory.path()); check(locked.replace(std::move(locked_document)), "cannot create locked fixture");
    const auto locked_before = locked.snapshot(); const auto locked_revision = locked.revision();
    check(!locked.create_vector_mask(VectorMaskInitialization::hide_all, "locked-vector") && locked.snapshot() == locked_before &&
          locked.revision() == locked_revision && !locked.can_undo(), "vector mask ignored a structure lock");
    std::cout << "VECTOR_MASK_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

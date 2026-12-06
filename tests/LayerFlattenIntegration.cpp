#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Two frames, transparent pixels and a hidden layer exercise publication and
// background compositing without relying on the implementation's planner.
Document fixture() {
    Document document;
    document.extent = {2, 1};
    document.timeline.frameCount = 2;
    auto first = makeRasterLayer(2, 1, 0);
    first.pixels[0] = 0x80ff0000U;
    auto second = makeRasterLayer(2, 1, 0);
    second.pixels[0] = 0x4000ff00U;
    auto top = makeRasterLayer(2, 1, 0);
    top.pixels[1] = 0x800000ffU;
    document.assets.emplace_back(RasterAsset{"first", std::move(first)});
    document.assets.emplace_back(RasterAsset{"second", std::move(second)});
    document.assets.emplace_back(RasterAsset{"top", std::move(top)});
    document.assets.emplace_back(RasterAsset{"hidden", makeRasterLayer(2, 1, 0xffff00ffU)});
    DynamicBitmapContent animated; animated.frameIndices = {0, 1};
    document.layers.emplace_back(DynamicBitmapLayer{{"base", "Base"}, std::move(animated)});
    document.layers.emplace_back(StaticBitmapLayer{{"top-layer", "Top"}, StaticSource{"top"}});
    LayerProperties hidden{"hidden-layer", "Hidden"}; hidden.visible = false;
    document.layers.emplace_back(StaticBitmapLayer{hidden, StaticSource{"hidden"}});
    document.frames = {{0, {{"base", "first"}}}, {1, {{"base", "second"}}}};
    return document;
}
} // namespace

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    check(directory.isValid(), "cannot create test resources");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("base") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}),
          "cannot create flatten fixture");
    const auto saved = directory.path() / "flatten-source.iisc";
    check(art.save(saved), "cannot save source fixture");
    const auto source = iiFileProvider::native::File::read(saved);
    const auto initial = art.snapshot();
    const auto selection = art.selection_mask_handle();
    check(art.flatten_image(), "flatten command failed");
    check(art.document().layers.size() == 1 && art.selected() != "base" &&
          art.selection_mask_handle() == selection && !findAsset(art.document(), "hidden"),
          "flatten did not replace layers and retain selection");
    const auto frame0 = renderFrame(art.document(), 0);
    const auto frame1 = renderFrame(art.document(), 1);
    check(frame0.ok() && frame1.ok() &&
          frame0.pixels.pixels == std::vector<std::uint32_t>({0xffff7f7fU, 0xff7f7fffU}) &&
          frame1.pixels.pixels == std::vector<std::uint32_t>({0xffbfffbfU, 0xff7f7fffU}),
          "flatten did not composite every frame over white");
    check(iiFileProvider::native::File::read(saved) == source, "flatten changed the saved source");
    const auto flattened = art.snapshot();
    check(art.undo() && art.snapshot() == initial && art.selected() == "base" &&
          art.selection_mask_handle() == selection && art.redo() && art.snapshot() == flattened,
          "flatten was not one reversible transaction");
    BitmapBrush brush; brush.size = 1; brush.argb = 0xff112233U;
    check(art.begin({0.5, 0.5}, 1, brush), "cannot begin stroke fixture");
    const auto stroke_snapshot = art.snapshot();
    check(!art.flatten_image() && art.stroke_active() && art.snapshot() == stroke_snapshot,
          "flatten cancelled or committed an active stroke");
    art.cancel();

    Artwork tight_history(directory.path(), 256);
    check(tight_history.replace(fixture()), "cannot create history-budget fixture");
    const auto history_snapshot = tight_history.snapshot();
    const auto history_revision = tight_history.revision();
    check(!tight_history.flatten_image() && tight_history.snapshot() == history_snapshot &&
          tight_history.revision() == history_revision && !tight_history.can_undo(),
          "flatten history-budget failure changed the document");

    auto locked_document = fixture();
    locked_document.relations.locks.setLayer("base", LayerLock::Structure);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_document)), "cannot create locked fixture");
    const auto locked_snapshot = locked.snapshot();
    const auto locked_revision = locked.revision();
    check(!locked.flatten_image() && locked.snapshot() == locked_snapshot &&
          locked.revision() == locked_revision, "locked flatten changed the document");

    Document large;
    large.extent = {8192, 8192}; large.timeline.frameCount = 2;
    large.assets.emplace_back(RasterAsset{"small", makeRasterLayer(1, 1, 0xffffffffU)});
    large.layers.emplace_back(StaticBitmapLayer{{"small-layer", "Small"}, StaticSource{"small"}});
    Artwork limited(directory.path());
    check(limited.replace(std::move(large)), "cannot create large fixture");
    const auto before_limit = limited.snapshot();
    const auto limit_revision = limited.revision();
    check(!limited.flatten_image() && limited.snapshot() == before_limit &&
          limited.revision() == limit_revision, "flatten ignored the render budget");
    std::cout << "LAYER_FLATTEN_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

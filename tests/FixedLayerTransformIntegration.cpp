#include <Canvas/Artwork.h>
#include <Canvas/LayerFixedTransform.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// The test owns its fixture and never constructs a native application window.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
Document fixture() {
    Document doc; doc.extent = {12, 10};
    auto first = makeRasterLayer(6, 5, 0);
    first.pixels[1 * 6 + 1] = 0xffff0000U;
    first.pixels[1 * 6 + 2] = 0xff0000ffU;
    first.pixels[3 * 6 + 3] = 0xff00ff00U;
    doc.assets.emplace_back(RasterAsset{"first-pixels", std::move(first)});
    doc.assets.emplace_back(RasterAsset{"second-pixels", makeRasterLayer(1, 1, 0xffffffffU)});
    LayerProperties first_layer{"first", "First"}; first_layer.transform.translationX = 4; first_layer.transform.translationY = 2;
    LayerProperties second_layer{"second", "Second"}; second_layer.transform.translationX = 9;
    doc.layers.emplace_back(StaticBitmapLayer{first_layer, StaticSource{"first-pixels"}});
    doc.layers.emplace_back(StaticBitmapLayer{second_layer, StaticSource{"second-pixels"}});
    return doc;
}
std::uint32_t pixel(const FrameRenderResult& frame, int x, int y) {
    return frame.pixels.pixels[std::size_t(y) * frame.pixels.width + x];
}
}
int main(int argc, char** argv) try {
    require(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(), "cannot create a private transform fixture");
    Artwork art(directory.path());
    require(art.replace(fixture()) && art.select("first"), "cannot initialize a transform fixture");
    const auto initial = art.snapshot();
    struct Case { FixedLayerTransform operation; int rx, ry, bx, by, gx, gy; };
    const std::vector<Case> cases{
        {FixedLayerTransform::rotate_180, 7,5, 6,5, 5,3},
        {FixedLayerTransform::rotate_clockwise, 7,3, 7,4, 5,5},
        {FixedLayerTransform::rotate_counterclockwise, 5,5, 5,4, 7,3},
        {FixedLayerTransform::flip_horizontal, 7,3, 6,3, 5,5},
        {FixedLayerTransform::flip_vertical, 5,5, 6,5, 7,3},
    };
    for (const auto& test : cases) {
        require(art.transform_fixed_layers(test.operation, 0), "fixed transform failed");
        const auto frame = renderFrame(art.document(), 0);
        require(frame.ok() && pixel(frame, test.rx, test.ry) == 0xffff0000U &&
                pixel(frame, test.bx, test.by) == 0xff0000ffU && pixel(frame, test.gx, test.gy) == 0xff00ff00U &&
                pixel(frame, 9, 0) == 0xffffffffU && art.document().extent == CanvasExtent{12, 10},
                "fixed transform used the canvas center or affected an unrelated layer");
        require(art.undo() && art.snapshot() == initial, "fixed transform was not one reversible edit");
        require(art.redo() && art.undo() && art.snapshot() == initial, "fixed transform redo did not restore one edit");
    }
    require(art.select_all_layers() && art.transform_fixed_layers(FixedLayerTransform::flip_horizontal, 0),
            "cannot flip all selected layers");
    const auto combined = renderFrame(art.document(), 0);
    require(combined.ok() && pixel(combined, 9, 3) == 0xffff0000U && pixel(combined, 5, 0) == 0xffffffffU &&
            art.selected_layers().size() == 2 && art.undo() && art.snapshot() == initial,
            "selected layers did not move together around their combined bounds");

    auto outside_doc = fixture(); layerProperties(outside_doc.layers.front()).transform.translationX = -10;
    Artwork outside(directory.path());
    require(outside.replace(std::move(outside_doc)) && outside.select("first") &&
            outside.transform_fixed_layers(FixedLayerTransform::flip_horizontal, 0), "off-canvas flip failed");
    const auto& t = layerProperties(*findLayer(outside.document(), "first")).transform;
    require(t.m11 == -1 && t.translationX == -5, "off-canvas pixels were excluded from the transform bounds");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("second", LayerLock::Transform);
    Artwork locked(directory.path());
    require(locked.replace(std::move(locked_doc)) && locked.select_all_layers(), "cannot create locked fixture");
    const auto locked_before = locked.snapshot();
    require(!locked.transform_fixed_layers(FixedLayerTransform::rotate_180, 0) && locked.snapshot() == locked_before &&
            !locked.can_undo(), "locked multi-layer transform was not atomic");

    // The simple stock background participates in the common selection bounds.
    auto background_doc = fixture();
    VectorPath background_path;
    background_path.commands = {MoveTo{{0, 0}}, LineTo{{12, 0}}, LineTo{{12, 10}},
                                LineTo{{0, 10}}, ClosePath{}};
    background_path.fill = SolidPaint{0xffffffffU};
    background_doc.assets.emplace_back(VectorAsset{"background", {12, 10}, {background_path}});
    background_doc.layers.insert(background_doc.layers.begin(),
        StaticVectorLayer{LayerProperties{"background-layer", "Background"}, StaticSource{"background"}});
    Artwork background(directory.path());
    require(background.replace(background_doc) && background.select_all_layers() &&
            background.transform_fixed_layers(FixedLayerTransform::flip_horizontal, 0),
            "stock background did not participate in a multi-layer transform");
    const auto& bg = layerProperties(*findLayer(background.document(), "background-layer")).transform;
    require(bg.m11 == -1 && bg.translationX == 12, "background transform used incorrect common bounds");

    // Complex vector shapes and exhausted scan budgets must fail before any edit.
    auto& complex = std::get<VectorAsset>(background_doc.assets.back());
    complex.paths.push_back(background_path);
    Artwork unsupported(directory.path());
    require(unsupported.replace(std::move(background_doc)) && unsupported.select_all_layers(),
            "cannot initialize unsupported vector fixture");
    const auto unsupported_before = unsupported.snapshot();
    require(!unsupported.transform_fixed_layers(FixedLayerTransform::flip_horizontal, 0) &&
            unsupported.snapshot() == unsupported_before && !unsupported.can_undo(),
            "unsupported vector transformation changed the document");
    const std::vector<std::string> limited_ids{"first"};
    require(!plan_fixed_layer_transform(art.document(), limited_ids, 0, FixedLayerTransform::flip_horizontal, 1),
            "transform scan ignored the caller's work budget");

    // A valid source can rotate beyond the supported coordinate domain. The
    // detached planner must reject the entire edit before any publication.
    auto overflow = fixture();
    auto& overflow_pixels = std::get<RasterAsset>(overflow.assets.front()).pixels;
    overflow_pixels = makeRasterLayer(1, 31, 0);
    overflow_pixels.pixels.front() = overflow_pixels.pixels.back() = 0xffffffffU;
    layerProperties(overflow.layers.front()).transform = {};
    layerProperties(overflow.layers.front()).transform.translationX = 2147483646.0;
    const std::vector<std::string> overflow_ids{"first"};
    require(!plan_fixed_layer_transform(overflow, overflow_ids, 0, FixedLayerTransform::rotate_clockwise,
                                        64ULL * 1024 * 1024),
            "rotation published coordinates outside the supported domain");

    Artwork mask_target(directory.path());
    require(mask_target.replace(fixture()) && mask_target.select("first") &&
            mask_target.create_layer_mask(0, LayerMaskInitialization::reveal_all) &&
            mask_target.select_layer_mask("first") && mask_target.layer_mask_selected(),
            "cannot initialize a raster mask target");
    const auto mask_before = mask_target.snapshot();
    require(!mask_target.transform_fixed_layers(FixedLayerTransform::flip_horizontal, 0) &&
            mask_target.snapshot() == mask_before && mask_target.layer_mask_selected(),
            "unsupported mask transform modified the layer or mask");

    require(art.select("first") && art.set_selection(SelectionGeometry::Rectangle, {4, 2}, {7, 5}),
            "cannot create pixel selection fixture");
    const auto selection_before = art.snapshot(); const auto selected_mask = art.selection_mask_handle();
    require(!art.transform_fixed_layers(FixedLayerTransform::rotate_180, 0) && art.snapshot() == selection_before &&
            art.selection_mask_handle() == selected_mask, "unsupported selected-pixel transform changed the document");
    require(!art.transform_fixed_layers(FixedLayerTransform::rotate_180, 999) && art.snapshot() == selection_before,
            "invalid frame changed the document");
    std::cout << "FIXED_LAYER_TRANSFORM_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/LayerContentBounds.h>
#include <Shared/EditorLayout.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <Document/TransparentBoundsScanner.h>
#include <Render/LayerRasterizationPass.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// A failed condition names the user-visible fit contract that regressed.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Each fixture owns its document and stays entirely inside the resource root.
Document fixture() {
    Document document;
    document.extent = {100, 80};
    auto pixels = makeRasterLayer(8, 6, 0);
    for (int y = 1; y < 5; ++y)
        for (int x = 2; x < 6; ++x)
            pixels.pixels[std::size_t(y) * pixels.width + x] = 0xff7799bbU;
    document.assets.emplace_back(RasterAsset{"background", makeRasterLayer(100, 80, 0xff123456U)});
    document.layers.emplace_back(StaticBitmapLayer{{"background-layer", "Background"}, StaticSource{"background"}});
    document.assets.emplace_back(RasterAsset{"fit-target", std::move(pixels)});
    LayerProperties properties{"fit-layer", "Selected"};
    properties.transform.translationX = 20;
    properties.transform.translationY = 30;
    document.layers.emplace_back(StaticBitmapLayer{properties, StaticSource{"fit-target"}});
    return document;
}

bool near(double a, double b) { return std::abs(a - b) < 0.001; }

// The caller, rather than the view, coordinates the SDK query and view update.
bool fit(CanvasView& view, const Artwork& art, FrameIndex frame) {
    const auto bounds = selected_layer_content_bounds(art.document(), art.selected(), frame,
                                                       art.active_canvas_region(), 64ULL * 1024 * 1024);
    return bounds.ok() && bounds.bounds && view.fit_layer(*bounds.bounds);
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated resources");
    Artwork art(directory.path());
    check(art.replace(fixture()), "cannot prepare the selected layer");
    const auto saved = art.snapshot();
    const auto revision = art.revision();
    const auto undo = art.can_undo();
    const auto redo = art.can_redo();
    CanvasView view(art);
    view.resize({0, 0, 400, 300});
    check(fit(view, art, 0), "cannot fit a visible layer");
    const auto expected = congregation::native::editor::fit(400, 300, 4, 4);
    check(near(view.viewport().scale, expected.scale) &&
          near(view.viewport().x + 22 * expected.scale, expected.x) &&
          near(view.viewport().y + 31 * expected.scale, expected.y),
          "fit did not use the selected layer's transformed nontransparent bounds");
    check(art.snapshot() == saved && art.revision() == revision &&
          art.can_undo() == undo && art.can_redo() == redo,
          "fitting a layer changed document or history");

    check(art.visible("fit-layer", false), "cannot hide the selected layer");
    const auto previous = view.viewport();
    check(!fit(view, art, 0) && near(view.viewport().scale, previous.scale) &&
          near(view.viewport().x, previous.x) && near(view.viewport().y, previous.y),
          "fitting a hidden layer changed the viewport");
    check(art.visible("fit-layer", true), "cannot restore the selected layer");
    auto empty = fixture();
    findRasterAsset(empty, "fit-target")->pixels = makeRasterLayer(8, 6, 0);
    check(art.replace(std::move(empty)), "cannot prepare empty layer");
    const auto before_empty = view.viewport();
    check(!fit(view, art, 0) && near(view.viewport().scale, before_empty.scale) &&
          near(view.viewport().x, before_empty.x) && near(view.viewport().y, before_empty.y),
          "fitting an empty layer changed the viewport");

    auto clipped = fixture();
    clipped.artboards.push_back({"board", "Board", {{24, 32}, {2, 2}}, 0xffffffffU, true});
    auto& clipped_properties = layerProperties(*findLayer(clipped, "fit-layer"));
    clipped_properties.artboardId = "board";
    // An owned layer's transform is relative to its artboard, not the document.
    clipped_properties.transform.translationX = -4;
    clipped_properties.transform.translationY = -2;
    check(art.replace(std::move(clipped)), "cannot prepare an artboard-clipped layer");
    const auto area = art.active_canvas_region();
    const FrameRenderTileRequest request{area, area.extent, RasterSampling::Nearest};
    const auto& layers = art.document().layers;
    const auto it = std::find_if(layers.begin(), layers.end(), [&](const auto& layer) {
        return layerProperties(layer).id == art.selected();
    });
    check(it != layers.end(), "artboard fixture lost its selected layer");
    const auto sample = renderFrameLayerTiles(art.document(), 0, std::size_t(it - layers.begin()), {request});
    if (!sample.ok()) throw std::runtime_error("artboard layer renderer: " + sample.message);
    const auto raster = LayerRasterizationPass{}(sample, request, true);
    if (!raster.ok()) throw std::runtime_error("artboard layer rasterization: " + raster.message);
    check(TransparentBoundsScanner{}(raster.pixels, area.origin).bounds.has_value(),
          "artboard layer renderer lost the visible pixels");
    check(fit(view, art, 0), "cannot fit an artboard-clipped layer");
    const auto small = congregation::native::editor::fit(400, 300, 2, 2);
    check(near(view.viewport().scale, small.scale) &&
          near(view.viewport().x + 24 * small.scale, small.x) &&
          near(view.viewport().y + 32 * small.scale, small.y),
          "fit included pixels outside the selected layer's artboard");

    auto timed = fixture();
    timed.timeline.frameCount = 2;
    layerProperties(*findLayer(timed, "fit-layer")).frameRange = LayerFrameRange{1, 1};
    check(art.replace(std::move(timed)), "cannot prepare a frame-limited layer");
    view.set_frame(0);
    const auto before_frame = view.viewport();
    check(!fit(view, art, 0) && near(view.viewport().scale, before_frame.scale) &&
          near(view.viewport().x, before_frame.x) && near(view.viewport().y, before_frame.y),
          "fit used content outside the current frame");
    view.set_frame(1);
    check(fit(view, art, 1), "fit ignored the selected layer's active frame");

    auto grouped = fixture();
    check(grouped.relations.groups.insert({"hidden-group", "Hidden", "", LayerGroupMode::PassThrough, false}) &&
          grouped.relations.groups.assign("fit-layer", "hidden-group") && art.replace(std::move(grouped)),
          "cannot prepare a hidden layer group");
    view.set_frame(0);
    const auto before_group = view.viewport();
    check(!fit(view, art, 0) && near(view.viewport().scale, before_group.scale) &&
          near(view.viewport().x, before_group.x) && near(view.viewport().y, before_group.y),
          "fit ignored inherited group visibility");

    auto large = fixture();
    large.extent = {9000, 9000};
    check(art.replace(std::move(large)), "cannot prepare the oversized search domain");
    const auto before_budget = view.viewport();
    check(!fit(view, art, 0) && near(view.viewport().scale, before_budget.scale) &&
          near(view.viewport().x, before_budget.x) && near(view.viewport().y, before_budget.y),
          "over-budget fit changed the viewport");
    std::cout << "CANVAS_FIT_LAYER_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

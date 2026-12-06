#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/RulerGeometry.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSharedCanvas>

#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// This headless fixture owns its document and widget tree. No operating-system
// window, external clipboard or user document is used by the test.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
template<class T> T take(ii::core::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}
void good(ii::core::Result<void> result) {
    if (!result) throw std::runtime_error(result.error().message);
}
Document fixture() {
    Document doc; doc.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0xffffffffU);
    pixels.pixels[0] = 0xffff0000U; pixels.pixels[3] = 0xff0000ffU;
    doc.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    doc.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"pixels"}});
    return doc;
}
const ii::gui::ImageRun& tile(const ii::gui::CanvasFrame& frame) {
    const auto is_tile = [](const auto& image) {
        return image.image && image.image->width() == 4 && image.image->height() == 2;
    };
    for (const auto& image : frame.images) if (is_tile(image)) return image;
    for (const auto& layer : frame.overlays) for (const auto& image : layer.images)
        if (is_tile(image)) return image;
    throw std::runtime_error("cannot locate the asymmetric canvas tile");
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "an isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create aspect ratio fixture");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("layer"), "cannot create aspect document");
    const auto original = art.snapshot();
    check(art.set_pixel_aspect_ratio({2, 1}) && art.document().pixelAspectRatio == DocumentPixelAspectRatio{2, 1},
          "the document ratio was not set");
    const auto non_square = art.snapshot();
    check(art.undo() && art.snapshot() == original && art.redo() && art.snapshot() == non_square,
          "the document ratio was not one reversible edit");
    const auto revision = art.revision(), history = art.history_generation();
    auto tree = std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) { task(); });
    auto host = take(tree->content_host({}, "aspect-host", {160, 160}));
    ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder) -> ii::core::Result<void> {
        auto item = builder.absolute_stack({}, "aspect-canvas", {160, 160});
        if (!item) return std::unexpected(item.error()); surface = *item; return {};
    }));
    (void)take(tree->drawing_snapshot({160, 160}));
    CanvasView canvas(art); canvas.rulers = false; canvas.attach(surface);
    const auto fit_tile = tile(take(tree->drawing_snapshot({160, 160})));
    check(std::abs(fit_tile.bounds.width / fit_tile.bounds.height - 4) < .01 &&
          fit_tile.bounds.width <= 160 && fit_tile.bounds.height <= 160,
          "fit did not use the corrected document extent");
    const auto rulers = canvas_ruler_geometry(10, 20, 2, 1, 3, 4, 8, 6);
    check(rulers.left == 16 && rulers.top == 24 && rulers.width == 16 && rulers.height == 6 &&
          rulers.step < rulers.step_y, "ruler geometry did not use independent horizontal and vertical scales");
    // The same owner-controlled notifications used by the application must
    // update the display after edits and their undo/redo transitions.
    art.document_prepared = [&](const auto& change, const auto& before, const auto& after) {
        canvas.prepare_change(change, before, after);
    };
    art.document_changed = [&](const auto& change) { canvas.refresh_change(change); };
    check(canvas.pixel_aspect_correction(), "non-square documents must initially use corrected view");
    check(canvas.set_pixel_aspect_correction(false), "cannot disable pixel aspect correction");
    const auto uncorrected = tile(take(tree->drawing_snapshot({160, 160})));
    const auto before_center = canvas.document_point(80, 80);
    check(canvas.set_pixel_aspect_correction(true), "cannot enable pixel aspect correction");
    const auto corrected = tile(take(tree->drawing_snapshot({160, 160})));
    const auto after_center = canvas.document_point(80, 80);
    check(std::abs(corrected.bounds.width - 2 * uncorrected.bounds.width) < .01 &&
          std::abs(corrected.bounds.height - uncorrected.bounds.height) < .01 &&
          std::abs(before_center.x - after_center.x) < 1e-9 && std::abs(before_center.y - after_center.y) < 1e-9,
          "correction did not scale horizontally around the same document center");
    check(art.snapshot() == non_square && art.revision() == revision && art.history_generation() == history,
          "a view-only correction changed the document or history");
    const auto v = canvas.viewport();
    const double x = v.x + 1.5 * v.scale * 2, y = v.y + .5 * v.scale;
    const auto mapped = canvas.document_point(x, y);
    check(std::abs(mapped.x - 1.5) < 1e-9 && std::abs(mapped.y - .5) < 1e-9,
          "corrected display and input use different coordinates");
    check(canvas.set_view_flipped(true), "cannot combine reflection with correction");
    const auto reflected = canvas.document_point(v.width - x, y);
    check(std::abs(reflected.x - 1.5) < 1e-9 && std::abs(reflected.y - .5) < 1e-9,
          "reflection and pixel aspect correction disagree about input");
    const auto prior_center = canvas.document_point(80, 80);
    check(art.set_pixel_aspect_ratio({1, 2}), "cannot change pixel aspect metadata in the open view");
    const auto resized = tile(take(tree->drawing_snapshot({160, 160})));
    const auto next_center = canvas.document_point(80, 80);
    check(std::abs(resized.bounds.width * 4 - corrected.bounds.width) < .01 &&
          std::abs(next_center.x - prior_center.x) < 1e-9,
          "a document aspect edit failed to repaint around the same center");
    check(art.undo(), "cannot undo the live ratio edit");
    const auto restored = tile(take(tree->drawing_snapshot({160, 160})));
    check(std::abs(restored.bounds.width - corrected.bounds.width) < .01 &&
          std::abs(canvas.document_point(80, 80).x - prior_center.x) < 1e-9,
          "undo did not restore corrected display geometry");
    check(canvas.fit_layer({{0, 0}, {4, 2}}), "cannot fit layer in the corrected reflected view");
    const auto layer_fit = tile(take(tree->drawing_snapshot({160, 160})));
    check(std::abs(layer_fit.bounds.width / layer_fit.bounds.height - 4) < .01 &&
          layer_fit.bounds.width <= 160 && layer_fit.bounds.height <= 160,
          "fit layer ignored corrected pixel proportions");
    using K = ii::gui::WidgetInputKind;
    canvas.tool = "pan";
    check(canvas.input({.kind=K::pointer_down, .x=80, .y=80, .buttons=1}).has_value(), "cannot begin pan");
    check(!canvas.set_pixel_aspect_correction(false) && canvas.pixel_aspect_correction(),
          "aspect correction changed coordinates in the middle of a gesture");
    check(canvas.input({.kind=K::pointer_up, .x=80, .y=80}).has_value(), "cannot finish pan");
    std::cout << "PIXEL_ASPECT_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

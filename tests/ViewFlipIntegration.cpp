#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/CanvasMirror.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// The fixture owns a headless widget tree and an isolated resources directory;
// no application window, screen, clipboard or external service is accessed.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class T> T take(ii::core::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}
void good(ii::core::Result<void> result) {
    if (!result) throw std::runtime_error(result.error().message);
}
Document fixture() {
    Document document; document.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0xffffffffU);
    pixels.pixels[0] = 0xffff0000U; pixels.pixels[3] = 0xff0000ffU;
    pixels.pixels[4] = 0xff00ff00U; pixels.pixels[7] = 0xff000000U;
    document.assets.emplace_back(RasterAsset{"asymmetric", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"asymmetric"}});
    return document;
}
// Canvas tiles may occur in the root frame or a clipped widget overlay.
const ii::gui::ImageRun& tile(const ii::gui::CanvasFrame& frame) {
    const auto matching = [](const auto& image) {
        return image.image && image.image->width() == 4 && image.image->height() == 2;
    };
    for (const auto& image : frame.images) if (matching(image)) return image;
    for (const auto& overlay : frame.overlays)
        for (const auto& image : overlay.images) if (matching(image)) return image;
    throw std::runtime_error("cannot locate the asymmetric canvas tile");
}
}
int main(int argc, char** argv) try {
    require(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(), "cannot create the view flip fixture");
    // The scene conversion preserves the caller's input, reverses only pixel
    // order, and keeps labels legible while their geometry follows the view.
    ii::gui::WidgetDrawing scene;
    scene.panels.push_back({{10, 3, 20, 8}, {}, {}});
    scene.texts.push_back({{10, 2, 20, 8}, "Label"});
    scene.texts.back().clip = ii::gui::Rect{12, 2, 5, 8};
    auto color_pair = take(ii::gui::rgba_image(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    scene.images.push_back({{10, 3, 20, 8}, color_pair});
    scene.images.back().source = {0.1f, 0, 0.25f, 1};
    CanvasMirrorCache cache;
    auto mirrored_scene = mirror_canvas_drawing(scene, 100, cache);
    require(mirrored_scene.has_value() && scene.images.front().image == color_pair &&
            mirrored_scene->panels.front().bounds.x == 70 && mirrored_scene->texts.front().bounds.x == 70 &&
            mirrored_scene->texts.front().text == "Label" &&
            mirrored_scene->texts.front().alignment == ii::gui::TextAlignment::right &&
            mirrored_scene->texts.front().clip->x == 83 &&
            std::abs(mirrored_scene->images.front().source.x - .65f) < 1e-6 &&
            mirrored_scene->images.front().image->rgba().front() == 0 &&
            mirrored_scene->images.front().image->rgba()[2] == 255,
            "mirroring did not preserve legible text, clipping or reflected image data");
    const auto cached_scene = mirror_canvas_drawing(scene, 100, cache);
    require(cached_scene && cached_scene->images.front().image == mirrored_scene->images.front().image &&
            !mirror_canvas_drawing(scene, std::numeric_limits<double>::quiet_NaN(), cache),
            "mirrored image caching or invalid viewport validation failed");

    Artwork art(directory.path());
    require(art.replace(fixture()) && art.select("layer"), "cannot initialize the view flip fixture");
    const auto document = art.snapshot();
    const auto revision = art.revision();
    const auto history = art.history_generation();
    auto tree = std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) { task(); });
    auto host = take(tree->content_host({}, "view-flip-host", {160, 160}));
    ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder) -> ii::core::Result<void> {
        auto item = builder.absolute_stack({}, "view-flip-canvas", {160, 160});
        if (!item) return std::unexpected(item.error());
        surface = *item; return {};
    }));
    (void)take(tree->drawing_snapshot({160, 160}));
    CanvasView canvas(art); canvas.rulers = false; canvas.attach(surface);
    // Reproduce the application's owner-thread invalidation wiring so edits
    // and Undo exercise the real tile cache rather than stale fixture pixels.
    art.document_prepared = [&](const auto& change, const auto& before, const auto& after) {
        canvas.prepare_change(change, before, after);
    };
    art.document_changed = [&](const auto& change) { canvas.refresh_change(change); };
    const auto original = take(tree->drawing_snapshot({160, 160}));
    const auto original_tile = tile(original);
    const auto original_bytes = original_tile.image->rgba();
    require(!canvas.view_flipped() && canvas.set_view_flipped(true) && canvas.view_flipped(),
            "cannot enable view-only horizontal flip");
    const auto reflected = take(tree->drawing_snapshot({160, 160}));
    const auto reflected_tile = tile(reflected);
    const auto reflected_bytes = reflected_tile.image->rgba();
    require(std::abs(reflected_tile.bounds.x - (160 - original_tile.bounds.x - original_tile.bounds.width)) < .01,
            "the reflected tile was not mirrored about the viewport");
    for (std::size_t y = 0; y < 2; ++y) for (std::size_t x = 0; x < 4; ++x)
        for (std::size_t channel = 0; channel < 4; ++channel)
            require(reflected_bytes[(y * 4 + x) * 4 + channel] == original_bytes[(y * 4 + 3 - x) * 4 + channel],
                    "the canvas tile pixels were not reflected");
    require(art.snapshot() == document && art.revision() == revision && art.history_generation() == history,
            "view flip changed the document or history");

    const auto before_zoom = canvas.viewport();
    constexpr double anchor_x = 80, anchor_y = 80;
    const double world_x = (before_zoom.width - anchor_x - before_zoom.x) / before_zoom.scale;
    const double world_y = (anchor_y - before_zoom.y) / before_zoom.scale;
    canvas.zoom(1.25, anchor_x, anchor_y);
    const auto after_zoom = canvas.viewport();
    require(std::abs((after_zoom.width - anchor_x - after_zoom.x) / after_zoom.scale - world_x) < 1e-9 &&
            std::abs((anchor_y - after_zoom.y) / after_zoom.scale - world_y) < 1e-9,
            "zoom moved the document point beneath the mirrored pointer");

    using K = ii::gui::WidgetInputKind;
    canvas.tool = "pan";
    require(canvas.input({.kind=K::pointer_down, .x=80, .y=80, .buttons=1}).has_value() &&
            canvas.input({.kind=K::pointer_move, .x=90, .y=80, .buttons=1}).has_value() &&
            canvas.input({.kind=K::pointer_up, .x=90, .y=80}).has_value(),
            "cannot pan the mirrored view");
    const auto after_pan = canvas.viewport();
    require(std::abs(after_pan.x - (after_zoom.x - 10)) < 1e-9 &&
            std::abs(after_pan.y - after_zoom.y) < 1e-9,
            "horizontal panning moved the mirrored view in the wrong screen direction");
    canvas.tool = "select";
    const auto screen_x = [&](double x) { return after_pan.width - after_pan.x - x * after_pan.scale; };
    const auto screen_y = [&](double y) { return after_pan.y + y * after_pan.scale; };
    const auto mapped = canvas.document_point(screen_x(1), screen_y(1));
    require(std::abs(mapped.x - 1) < 1e-9 && std::abs(mapped.y - 1) < 1e-9,
            "external drop placement did not use mirrored document coordinates");
    require(canvas.input({.kind=K::pointer_down, .x=screen_x(1), .y=screen_y(1), .buttons=1}).has_value(),
            "cannot begin a mirrored layer gesture");
    require(!canvas.set_view_flipped(false) && canvas.view_flipped(),
            "changing orientation during a gesture changed the input coordinate system");
    require(canvas.input({.kind=K::pointer_up, .x=screen_x(2), .y=screen_y(1)}).has_value(),
            "cannot finish a mirrored layer gesture");
    require(std::abs(layerProperties(*findLayer(art.document(), "layer")).transform.translationX - 1) < 1e-9,
            "mirrored input targeted the wrong document position");
    require(art.undo() && art.snapshot() == document, "mirrored gesture was not reversible");
    require(canvas.set_view_flipped(false) && !canvas.view_flipped(), "cannot restore the original view");
    const auto restored = take(tree->drawing_snapshot({160, 160}));
    const auto& restored_tile = tile(restored);
    const auto restored_bytes = restored_tile.image->rgba();
    require(std::equal(original_bytes.begin(), original_bytes.end(), restored_bytes.begin(), restored_bytes.end()),
            "turning the view flip off did not restore the original pixels");

    require(art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {2, 2}) && canvas.begin_quick_mask(),
            "cannot initialize the asymmetric quick-mask overlay");
    canvas.render();
    const auto plain_mask_frame = take(tree->drawing_snapshot({160, 160}));
    const auto overlay_image = [](const ii::gui::CanvasFrame& frame) -> std::shared_ptr<const ii::gui::RasterImage> {
        const auto match = [](const auto& item) { return item.image && item.image->width() == 160 && item.image->height() == 160; };
        for (const auto& item : frame.images) if (match(item)) return item.image;
        for (const auto& layer : frame.overlays) for (const auto& item : layer.images) if (match(item)) return item.image;
        throw std::runtime_error("cannot locate the quick-mask overlay");
    };
    const auto plain_mask = overlay_image(plain_mask_frame);
    require(canvas.set_view_flipped(true), "cannot mirror an idle quick-mask session");
    const auto mirrored_mask_frame = take(tree->drawing_snapshot({160, 160}));
    const auto mirrored_mask = overlay_image(mirrored_mask_frame);
    for (std::size_t y = 0; y < 160; ++y) for (std::size_t x = 0; x < 160; ++x)
        for (std::size_t channel = 0; channel < 4; ++channel)
            require(mirrored_mask->rgba()[(y * 160 + x) * 4 + channel] ==
                        plain_mask->rgba()[(y * 160 + 159 - x) * 4 + channel],
                    "quick-mask overlay did not follow the mirrored view");
    require(art.snapshot() == document, "mirroring quick mask modified the document");
    std::cout << "VIEW_FLIP_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

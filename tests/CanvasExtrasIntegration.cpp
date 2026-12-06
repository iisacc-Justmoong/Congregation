#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/SelectionEdgesPolicy.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Fail with the visible contract that regressed rather than an SDK error code.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Widget construction is synchronous and owned by this test's headless tree.
template<class T> T take(ii::core::Result<T> result) {
    if (!result) {
        if (result.error().cause) std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
    return std::move(*result);
}
void good(ii::core::Result<void> result) {
    if (!result) {
        if (result.error().cause) std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
}
} // namespace

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    require(directory.isValid(), "cannot create isolated canvas resources");
    Artwork artwork(directory.path());
    require(artwork.create(32, 32) && artwork.set_selection(SelectionGeometry::Rectangle, {4, 4}, {24, 24}),
            "cannot create the selected canvas fixture");
    const auto snapshot = artwork.snapshot();
    const auto revision = artwork.revision();
    const auto selected = artwork.selection_mask_handle();
    const auto can_undo = artwork.can_undo();
    const auto can_redo = artwork.can_redo();

    auto tree = std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) { task(); });
    auto host = take(tree->content_host({}, "canvas-host", {160, 160}));
    ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder) -> ii::core::Result<void> {
        auto root = builder.absolute_stack({}, "canvas", {160, 160});
        if (!root) return std::unexpected(root.error());
        surface = *root;
        return {};
    }));
    (void)take(tree->drawing_snapshot({160, 160}));
    CanvasView canvas(artwork);
    canvas.rulers = false;
    canvas.grid = true;
    canvas.attach(surface);
    canvas.extras = true;
    unsigned applied = 0;
    artwork.pixel_selection_applied = [&] { ++applied; canvas.selection_edges = true; };
    canvas.selection_edges = false;
    const auto generation = artwork.history_generation();
    require(artwork.set_selection(SelectionGeometry::Rectangle, {4, 4}, {24, 24}) &&
            applied == 1 && canvas.selection_edges && artwork.history_generation() == generation &&
            artwork.revision() == revision && artwork.selection_mask_handle() == selected,
            "reselecting an identical region did not restore the outline without editing history");
    canvas.render();
    const auto shown = take(tree->drawing_snapshot({160, 160}));

    canvas.selection_edges = false;
    canvas.render();
    const auto edges_hidden = take(tree->drawing_snapshot({160, 160}));
    canvas.selection_edges = true;
    canvas.extras = false;
    canvas.render();
    const auto hidden = take(tree->drawing_snapshot({160, 160}));
    // iiGUI may place clipped widget drawings in overlay layers rather than
    // the root frame; both are part of the same rendered canvas.
    const auto panels = [](const auto& frame) {
        auto count = frame.panels.size();
        for (const auto& layer : frame.overlays) count += layer.panels.size();
        return count;
    };
    const auto images = [](const auto& frame) {
        auto count = frame.images.size();
        for (const auto& layer : frame.overlays) count += layer.images.size();
        return count;
    };
    require(panels(shown) == panels(edges_hidden) && images(shown) == images(edges_hidden) + 1,
            "Selection Edges did not hide only the pixel-selection outline");
    const PixelSelectionIdentity prior{selected, {}};
    auto changed_mask = std::make_shared<RasterMask>(*selected);
    const PixelSelectionIdentity replacement{changed_mask, {}};
    require(!selection_edges_should_restore({}, {}) &&
            selection_edges_should_restore({}, prior) &&
            !selection_edges_should_restore(prior, prior) &&
            selection_edges_should_restore(prior, replacement) &&
            !selection_edges_should_restore(prior, {}),
            "Selection edges did not distinguish a new pixel selection from a layer change or deselection");
    require(panels(shown) > panels(hidden), "Extras did not hide the enabled grid");
    require(images(shown) > images(hidden), "Extras did not hide the selection outline");
    require(canvas.grid && artwork.selection_mask_handle() == selected && artwork.snapshot() == snapshot &&
            artwork.revision() == revision && artwork.can_undo() == can_undo && artwork.can_redo() == can_redo,
            "Hiding Extras changed a grid preference, document, selection, or history");

    canvas.extras = true;
    canvas.render();
    const auto restored = take(tree->drawing_snapshot({160, 160}));
    require(panels(restored) == panels(shown) && images(restored) == images(shown),
            "Showing Extras did not restore the enabled overlays");

    canvas.grid = false;
    canvas.selection_edges = false;
    canvas.extras = false;
    canvas.render();
    const auto hidden_without_grid = take(tree->drawing_snapshot({160, 160}));
    require(canvas.begin_quick_mask(), "cannot enter Quick Mask for the overlay fixture");
    canvas.render();
    const auto quick_mask = take(tree->drawing_snapshot({160, 160}));
    require(images(quick_mask) > images(hidden_without_grid),
            "Extras hid the Quick Mask editing overlay");
    canvas.extras = true;
    canvas.render();
    const auto quick_mask_shown = take(tree->drawing_snapshot({160, 160}));
    require(!canvas.grid && panels(quick_mask) == panels(quick_mask_shown),
            "Showing Extras enabled a grid that was individually disabled");
    // A headless canvas gesture must retain the multi-selection and move all
    // selected layers through the same document transaction.
    Document group_doc; group_doc.extent = {8, 8};
    group_doc.assets.emplace_back(RasterAsset{"lower-pixels", makeRasterLayer(8, 8, 0xffff0000U)});
    group_doc.assets.emplace_back(RasterAsset{"upper-pixels", makeRasterLayer(8, 8, 0xff00ff00U)});
    group_doc.layers.emplace_back(StaticBitmapLayer{{"lower", "Lower"}, StaticSource{"lower-pixels"}});
    group_doc.layers.emplace_back(StaticBitmapLayer{{"upper", "Upper"}, StaticSource{"upper-pixels"}});
    Artwork group_artwork(directory.path());
    require(group_artwork.replace(std::move(group_doc)) && group_artwork.select_all_layers(),
            "cannot prepare the multi-layer gesture");
    CanvasView group_canvas(group_artwork); group_canvas.rulers = false; group_canvas.tool = "select";
    group_canvas.attach(surface);
    const auto viewport = group_canvas.viewport();
    const auto screen_x = [&](double x) { return viewport.x + x * viewport.scale; };
    const auto screen_y = [&](double y) { return viewport.y + y * viewport.scale; };
    using K = ii::gui::WidgetInputKind;
    require(group_canvas.input({.kind=K::pointer_down, .x=screen_x(2), .y=screen_y(2), .buttons=1}).has_value() &&
            group_canvas.input({.kind=K::pointer_up, .x=screen_x(4), .y=screen_y(3)}).has_value(),
            "multi-layer canvas gesture failed");
    require(group_artwork.selected_layers().size() == 2 &&
            layerProperties(*findLayer(group_artwork.document(), "lower")).transform.translationX == 2 &&
            layerProperties(*findLayer(group_artwork.document(), "upper")).transform.translationX == 2 &&
            layerProperties(*findLayer(group_artwork.document(), "lower")).transform.translationY == 1 &&
            layerProperties(*findLayer(group_artwork.document(), "upper")).transform.translationY == 1,
            "canvas hit testing collapsed or partially moved the selected layers");
    std::cout << "CANVAS_EXTRAS_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

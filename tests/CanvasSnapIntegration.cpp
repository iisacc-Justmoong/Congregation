#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Exercise the same pointer entry point as a canvas without opening a window.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void drag(CanvasView& view, double x0, double y0, double x1, double y1, bool control = false) {
    using K = ii::gui::WidgetInputKind;
    for (const auto& input : {ii::gui::WidgetInput{.kind=K::pointer_down,.x=x0,.y=y0,.control=control,.buttons=1},
                              ii::gui::WidgetInput{.kind=K::pointer_move,.x=x1,.y=y1,.control=control,.buttons=1},
                              ii::gui::WidgetInput{.kind=K::pointer_up,.x=x1,.y=y1,.control=control}})
        require(view.input(input).has_value(), "Cannot deliver a canvas gesture");
}
bool selected(const Artwork& artwork, int x, int y) {
    const auto mask = artwork.selection_mask();
    return mask && mask->alpha[std::size_t(y) * mask->extent.width + x] != 0;
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(), "Cannot create the snap fixture");
    Artwork artwork(temporary.path());
    require(artwork.create(64, 64), "Cannot create the snap document");
    CanvasView view(artwork);
    view.tool = "rect-marquee";
    view.selection_antialias = false;
    view.grid = true;
    view.snap_settings.grid = true;
    const auto revision = artwork.revision();
    drag(view, 9, 10, 31, 31);
    require(selected(artwork, 30, 30) && !selected(artwork, 31, 30),
            "Disabled snapping changed the marquee");
    require(artwork.revision() == revision, "A view preference changed the document revision");

    view.snap_settings.enabled = true;
    view.grid = false;
    drag(view, 9, 10, 31, 31);
    require(!selected(artwork, 31, 30), "A hidden grid must not attract a marquee");
    view.grid = true;
    drag(view, 9, 10, 31, 31);
    require(selected(artwork, 31, 30) && selected(artwork, 30, 31),
            "A visible grid did not attract both marquee edges");

    view.snap_settings.grid = false;
    view.snap_settings.document_bounds = true;
    drag(view, 12, 12, 60, 60);
    require(selected(artwork, 63, 63), "Document edges did not attract the marquee");

    view.set_zoom(2);
    const auto viewport = view.viewport();
    const auto x = [&](double value) { return viewport.x + value * viewport.scale; };
    const auto y = [&](double value) { return viewport.y + value * viewport.scale; };
    drag(view, x(12), y(12), x(60), y(59));
    require(selected(artwork, 63, 58) && !selected(artwork, 63, 59),
            "The screen-space threshold or independent axes changed at 200 percent");

    Artwork reflected(temporary.path());
    require(reflected.create(64, 64) && reflected.set_pixel_aspect_ratio({2, 1}), "Cannot create aspect fixture");
    CanvasView reflected_view(reflected);
    reflected_view.tool = "rect-marquee";
    reflected_view.selection_antialias = false;
    reflected_view.snap_settings = {.enabled=true, .document_bounds=true};
    require(reflected_view.set_view_flipped(true), "Cannot reflect the fixture view");
    const auto reflected_viewport = reflected_view.viewport();
    const auto rx = [&](double value) { return reflected_viewport.width - (reflected_viewport.x + value * 2 * reflected_viewport.scale); };
    const auto ry = [&](double value) { return reflected_viewport.y + value * reflected_viewport.scale; };
    drag(reflected_view, rx(12), ry(12), rx(60.5), ry(60));
    require(selected(reflected, 63, 63), "Reflected non-square pixels used the wrong screen-space attraction");

    Artwork cropped(temporary.path());
    require(cropped.create(64, 64), "Cannot create crop fixture");
    CanvasView crop_view(cropped);
    crop_view.tool = "crop";
    crop_view.snap_settings = {.enabled=true, .document_bounds=true};
    drag(crop_view, 12, 12, 60, 60);
    require(crop_view.apply_crop() && cropped.document().extent == CanvasExtent{52, 52},
            "The crop boundary did not snap to the document edge");

    Artwork moved_crop(temporary.path());
    require(moved_crop.create(64, 64), "Cannot create the movable crop fixture");
    CanvasView moved_crop_view(moved_crop);
    moved_crop_view.tool = "crop";
    moved_crop_view.snap_settings = {.enabled=true, .document_bounds=true};
    drag(moved_crop_view, 12, 12, 40, 40);
    drag(moved_crop_view, 25, 25, 44, 44);
    require(moved_crop_view.apply_crop() && moved_crop.document().extent == CanvasExtent{28, 28} &&
                layerProperties(moved_crop.document().layers[0]).transform.translationX == -36 &&
                layerProperties(moved_crop.document().layers[0]).transform.translationY == -36,
            "Moving a crop did not preserve its size while snapping its edges");

    Artwork moving(temporary.path());
    require(moving.create(64, 64) && moving.import_pixels(makeRasterLayer(8, 8, 0xff334455), "moving", 10, 10),
            "Cannot create moving layer fixture");
    const auto moving_id = moving.selected();
    CanvasView move_view(moving);
    move_view.tool = "select";
    move_view.snap_settings = {.enabled=true, .document_bounds=true};
    drag(move_view, 12, 12, 60, 60);
    const auto position = [&] { return layerProperties(*findLayer(moving.document(), moving_id)).transform; };
    require(position().translationX == 56 && position().translationY == 56,
            "The dragged layer content did not snap by its edges");
    require(moving.undo(), "Cannot undo the snapped layer move");
    drag(move_view, 12, 12, 60, 60, true);
    require(position().translationX == 58 && position().translationY == 58,
            "Control did not temporarily bypass layer snapping");

    Artwork masked(temporary.path());
    require(masked.create(64, 64) && masked.import_pixels(makeRasterLayer(8, 8, 0xff334455), "masked", 10, 10),
            "Cannot create masked layer fixture");
    const auto masked_id = masked.selected();
    require(masked.create_layer_mask(0, LayerMaskInitialization::reveal_all) && masked.select(masked_id),
            "Cannot create an active layer mask");
    const auto masked_before = masked.snapshot();
    const auto masked_revision = masked.revision();
    CanvasView masked_view(masked);
    masked_view.tool = "select";
    masked_view.snap_settings = {.enabled=true, .document_bounds=true};
    std::string error;
    masked_view.error = [&](std::string value) { error = std::move(value); };
    drag(masked_view, 12, 12, 60, 60);
    require(masked.snapshot() == masked_before && masked.revision() == masked_revision && !error.empty(),
            "Unmeasurable masked content changed the document without reporting an error");

    Artwork layer_targets(temporary.path());
    require(layer_targets.create(96, 96) &&
                layer_targets.import_pixels(makeRasterLayer(8, 8, 0xff334455), "target", 40, 40),
            "Cannot create a snap target");
    const auto target_id = layer_targets.selected();
    require(layer_targets.import_pixels(makeRasterLayer(8, 8, 0xff667788), "moving", 10, 10),
            "Cannot create a moving target fixture");
    const auto moving_target_id = layer_targets.selected();
    CanvasView target_view(layer_targets);
    target_view.tool = "select";
    target_view.snap_settings = {.enabled=true, .document_bounds=false, .layers=true};
    const auto target_position = [&] {
        return layerProperties(*findLayer(layer_targets.document(), moving_target_id)).transform.translationX;
    };
    drag(target_view, 12, 12, 40, 12);
    require(target_position() == 40, "A moving layer did not snap to another layer's content");
    require(layer_targets.undo(), "The layer-target move could not be undone");
    drag(target_view, 12, 12, 15, 12);
    require(target_position() == 13, "A moving layer snapped back to its own old bounds");
    require(layer_targets.undo() && layer_targets.visible(target_id, false),
            "Cannot hide the target fixture");
    drag(target_view, 12, 12, 40, 12);
    require(target_position() == 38, "A hidden layer attracted a moving layer");
    require(layer_targets.undo() && layer_targets.visible(target_id, true),
            "Cannot restore the target fixture");
    drag(target_view, 12, 12, 40, 12, true);
    require(target_position() == 38 && layer_targets.undo(),
            "The move-tool modifier did not temporarily bypass layer snapping");

    using K = ii::gui::WidgetInputKind;
    require(target_view.input({.kind=K::pointer_down,.x=12,.y=12,.control=true,.buttons=1}).has_value() &&
                target_view.input({.kind=K::pointer_up,.x=40,.y=12}).has_value() && target_position() == 40 &&
                layer_targets.undo(),
            "Releasing the modifier before the move ended did not restore snapping");
    std::string stale_error;
    target_view.error = [&](std::string value) { stale_error = std::move(value); };
    require(target_view.input({.kind=K::pointer_down,.x=12,.y=12,.buttons=1}).has_value(),
            "Cannot begin the stale-target gesture");
    require(layer_targets.visible(target_id, false), "Cannot change a target during the gesture");
    const auto changed_revision = layer_targets.revision();
    const auto changed_snapshot = layer_targets.snapshot();
    require(target_view.input({.kind=K::pointer_up,.x=40,.y=12}).has_value(),
            "Cannot end the stale-target gesture");
    require(!stale_error.empty() && layer_targets.revision() == changed_revision &&
                layer_targets.snapshot() == changed_snapshot,
            "A stale target snapshot was used to commit an edit");
    require(layer_targets.visible(target_id, true), "Cannot restore the stale-target fixture");
    stale_error.clear();
    require(target_view.input({.kind=K::pointer_down,.x=12,.y=12,.buttons=1}).has_value() &&
                layer_targets.visible(target_id, false), "Cannot prepare a modified stale gesture");
    const auto modified_snapshot = layer_targets.snapshot();
    const auto modified_revision = layer_targets.revision();
    require(target_view.input({.kind=K::pointer_up,.x=40,.y=12,.shift=true}).has_value() &&
                !stale_error.empty() && layer_targets.snapshot() == modified_snapshot &&
                layer_targets.revision() == modified_revision,
            "Changing modifiers committed a gesture against stale targets");
    std::cout << "CANVAS_SNAP_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

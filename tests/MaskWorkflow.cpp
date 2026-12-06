#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Report the product operation's error together with the failed contract.
void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

// Build a deterministic two-layer document: only the left half of the base is opaque.
void make_layers(Artwork& art) {
    require(art.create(32, 32), "cannot create canvas");
    auto doc = art.document();
    doc.layers.clear(); doc.assets.clear(); doc.frames.clear();
    auto base = makeRasterLayer(32, 32, 0xff0000ffU);
    for (int y = 0; y < 32; ++y)
        for (int x = 16; x < 32; ++x) base.pixels[std::size_t(y) * 32 + x] = 0;
    doc.assets.emplace_back(RasterAsset{"base-pixels", std::move(base)});
    doc.assets.emplace_back(RasterAsset{"top-pixels", makeRasterLayer(32, 32, 0xffff0000U)});
    doc.layers.emplace_back(StaticBitmapLayer{{"base", "Base"}, StaticSource{"base-pixels"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"top", "Top"}, StaticSource{"top-pixels"}});
    require(art.replace(std::move(doc)), "cannot create layer fixture: " + art.error());
}

// Resolve the currently installed raster mask without confusing it with a selection mask.
const RasterAsset& mask(const Artwork& art, const std::string& layer_id) {
    const auto* item = findLayer(art.document(), layer_id);
    require(item && layerProperties(*item).appearance.rasterMask, "layer mask is missing");
    const auto* result = findRasterAsset(art.document(), layerProperties(*item).appearance.rasterMask->assetId);
    require(result != nullptr, "mask pixels are missing");
    return *result;
}

// Explicit Photoshop-style mask commands must preserve soft selections and
// remain separate from the existing adaptive timeline-button behavior.
void explicit_mask_commands(const std::filesystem::path& root) {
    const auto selection = [] {
        RasterMask result{{32, 32}, std::vector<std::uint8_t>(32 * 32, 0)};
        result.alpha[2 * 32 + 2] = 128; result.alpha[2 * 32 + 3] = 255;
        return result;
    };
    struct Case { LayerMaskInitialization mode; unsigned unselected, soft, selected; double outside; };
    constexpr Case cases[]{
        {LayerMaskInitialization::reveal_all, 255, 255, 255, 1},
        {LayerMaskInitialization::hide_all, 0, 0, 0, 0},
        {LayerMaskInitialization::reveal_selection, 0, 128, 255, 0},
        {LayerMaskInitialization::hide_selection, 255, 127, 0, 1},
    };
    for (const auto& item : cases) {
        Artwork art(root); make_layers(art);
        require(art.apply_selection_mask(selection()), "cannot prepare mask selection");
        const auto before = art.snapshot();
        require(art.create_layer_mask(0, item.mode), "explicit mask creation failed: " + art.error());
        const auto after = art.snapshot();
        const auto* layer = findLayer(art.document(), "top");
        const auto& descriptor = *layerProperties(*layer).appearance.rasterMask;
        const auto& pixels = mask(art, "top").pixels.pixels;
        require((pixels[0] & 255U) == item.unselected &&
                (pixels[2 * 32 + 2] & 255U) == item.soft &&
                (pixels[2 * 32 + 3] & 255U) == item.selected &&
                descriptor.outsideCoverage == item.outside,
                "mask command did not honor its selection and outside coverage");
        const auto revision = art.revision();
        require(!art.create_layer_mask(0, item.mode) && art.snapshot() == after && art.revision() == revision,
                "creating a second mask replaced the original");
        require(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after,
                "explicit mask creation was not one reversible edit");
        require(art.set_layer_mask_enabled(false), "cannot disable mask");
        const auto disabled = art.snapshot();
        const auto disabled_revision = art.revision();
        require(!layerProperties(*findLayer(art.document(), "top")).appearance.rasterMask->enabled &&
                art.set_layer_mask_enabled(false) && art.revision() == disabled_revision &&
                art.snapshot() == disabled, "disabling a mask was not idempotent");
        require(art.undo() && art.snapshot() == after && art.redo() && art.snapshot() == disabled,
                "mask enable state was not reversible");
        require(art.set_layer_mask_enabled(true) && art.remove_layer_mask() &&
                !layerProperties(*findLayer(art.document(), "top")).appearance.rasterMask,
                "mask could not be reenabled and deleted");
        require(art.undo() && layerProperties(*findLayer(art.document(), "top")).appearance.rasterMask,
                "deleting a mask was not reversible");
    }
    Artwork empty(root); make_layers(empty);
    const auto unchanged = empty.snapshot(); const auto revision = empty.revision();
    require(!empty.create_layer_mask(0, LayerMaskInitialization::reveal_selection) &&
            !empty.create_layer_mask(0, LayerMaskInitialization::hide_selection) &&
            empty.snapshot() == unchanged && empty.revision() == revision,
            "selection-based mask was created without a selection");
}

// A small dark stroke must be one independently undoable mask edit.
void paint_dark_mask(Artwork& art, double y = 8) {
    BitmapBrush brush; brush.argb = 0xff000000U; brush.size = 8; brush.hardness = 1;
    require(art.begin({6, y}, 1, brush), "mask stroke start failed: " + art.error());
    require(art.end({10, y}, 1), "mask stroke end failed: " + art.error());
}
}

int main(int argc, char** argv) try {
    require(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(), "cannot create isolated test resources");
    explicit_mask_commands(temporary.path());

    Artwork clipping(temporary.path()); make_layers(clipping);
    const auto initial = clipping.snapshot();
    require(clipping.toggle_clipping_mask(), "clipping could not be enabled: " + clipping.error());
    const auto* top = findLayer(clipping.document(), "top");
    require(top && layerProperties(*top).appearance.clippedToBelow, "clipping flag was not set");
    const auto frame = renderFrame(clipping.document(), 0);
    require(frame.ok() && (frame.pixels.pixels[8 * 32 + 8] >> 24) == 255 &&
            (frame.pixels.pixels[8 * 32 + 24] >> 24) == 0,
            "clipping did not use the lower layer alpha");
    const auto clipped = clipping.snapshot();
    const auto clipped_revision = clipping.revision();
    require(clipping.set_clipping_mask(true) && clipping.revision() == clipped_revision && clipping.snapshot() == clipped,
            "the create command disabled an existing clipping mask");
    require(clipping.undo() && clipping.snapshot() == initial && clipping.redo() && clipping.snapshot() == clipped,
            "clipping history did not restore both states");
    require(clipping.toggle_clipping_mask() && !layerProperties(*findLayer(clipping.document(), "top")).appearance.clippedToBelow,
            "clipping could not be disabled");
    require(clipping.select("base"), "cannot select base");
    const auto without_base = clipping.snapshot();
    require(!clipping.toggle_clipping_mask() && clipping.snapshot() == without_base,
            "clipping without a lower base changed the document");

    Artwork chain(temporary.path()); make_layers(chain);
    require(chain.toggle_clipping_mask() &&
            chain.import_pixels(makeRasterLayer(32, 32, 0xff00ff00U), "Third layer", 0, 0) &&
            chain.toggle_clipping_mask(), "cannot create clipping chain: " + chain.error());
    const auto chain_frame = renderFrame(chain.document(), 0);
    require(chain_frame.ok() && (chain_frame.pixels.pixels[8 * 32 + 8] >> 24) == 255 &&
            (chain_frame.pixels.pixels[8 * 32 + 24] >> 24) == 0,
            "clipping chain did not preserve the original base alpha");

    Artwork selection(temporary.path()); make_layers(selection);
    RasterMask selected{{32, 32}, std::vector<std::uint8_t>(32 * 32, 0)};
    selected.alpha[2 * 32 + 2] = 128; selected.alpha[2 * 32 + 3] = 255;
    require(selection.apply_selection_mask(std::move(selected)) && selection.create_layer_mask(0),
            "cannot create a mask from the selection: " + selection.error());
    const auto& selected_pixels = mask(selection, "top").pixels.pixels;
    require((selected_pixels[2 * 32 + 1] & 255U) == 0 &&
            (selected_pixels[2 * 32 + 2] & 255U) == 128 &&
            (selected_pixels[2 * 32 + 3] & 255U) == 255,
            "selection coverage was not preserved in the new mask");
    const auto before_selected_stroke = selection.snapshot();
    BitmapBrush selected_brush; selected_brush.argb = 0xff000000U; selected_brush.size = 6; selected_brush.hardness = 1;
    require(selection.begin({2, 2}, 1, selected_brush) && selection.end({3, 2}, 1),
            "cannot paint through the pixel selection");
    const auto& limited = mask(selection, "top").pixels.pixels;
    require((limited[2 * 32 + 1] & 255U) == 0 && (limited[2 * 32 + 2] & 255U) > 0 &&
            (limited[2 * 32 + 2] & 255U) < 128 && (limited[2 * 32 + 3] & 255U) < 255,
            "mask painting ignored the selection's partial coverage");
    require(selection.undo() && selection.snapshot() == before_selected_stroke,
            "selection-limited mask painting was not undoable");

    Artwork layer(temporary.path()); make_layers(layer);
    const auto content_before = findRasterAsset(layer.document(), "top-pixels")->pixels.pixels;
    require(layer.create_layer_mask(0) && layer.layer_mask_selected(), "mask creation did not select mask editing");
    const auto created = layer.snapshot();
    paint_dark_mask(layer);
    require(mask(layer, "top").pixels.pixels[8 * 32 + 8] != 0xffffffffU,
            "the mask stroke did not change coverage");
    require(findRasterAsset(layer.document(), "top-pixels")->pixels.pixels == content_before,
            "painting the mask changed the layer content");
    const auto painted = layer.snapshot();
    require(layer.undo() && layer.snapshot() == created && layer.redo() && layer.snapshot() == painted,
            "mask paint undo/redo did not restore the document");
    BitmapBrush eraser; eraser.size = 8; eraser.hardness = 1; eraser.eraser = true;
    require(layer.begin({6, 8}, 1, eraser) && layer.end({10, 8}, 1), "mask eraser failed");
    require((mask(layer, "top").pixels.pixels[8 * 32 + 8] & 255U) > 200,
            "mask eraser did not restore coverage");
    require(layer.undo() && layer.snapshot() == painted, "mask eraser was not undoable");
    require(layer.select("top") && !layer.layer_mask_selected() && layer.select_layer_mask("top") && layer.layer_mask_selected(),
            "content and mask selection did not switch independently");

    require(layer.duplicate_layer(), "cannot duplicate the masked layer: " + layer.error());
    const auto duplicate = layer.selected();
    const auto original_mask = mask(layer, "top").pixels.pixels;
    require(layer.select_layer_mask(duplicate), "cannot select duplicate mask");
    const auto before_detach = layer.snapshot();
    paint_dark_mask(layer, 20);
    const auto after_detach = layer.snapshot();
    require(mask(layer, duplicate).pixels.pixels != original_mask && mask(layer, "top").pixels.pixels == original_mask &&
            mask(layer, duplicate).id != mask(layer, "top").id,
            "editing a duplicated mask changed the original mask");
    require(layer.undo() && layer.snapshot() == before_detach && layer.redo() && layer.snapshot() == after_detach,
            "shared mask detachment and paint were not one undoable edit");
    const auto before_remove = layer.snapshot();
    require(layer.remove_layer_mask() && !layerProperties(*findLayer(layer.document(), duplicate)).appearance.rasterMask &&
            findLayer(layer.document(), duplicate), "removing a mask removed the layer");
    require(layer.undo() && layer.snapshot() == before_remove, "mask removal was not undoable");
    const auto output = temporary.path() / "mask-workflow.iisc";
    require(layer.save(output), "cannot save mask document");
    Artwork reopened(temporary.path());
    require(reopened.open(output) && reopened.snapshot() == layer.snapshot(), "mask document did not reopen intact");

    Artwork cleanup(temporary.path()); make_layers(cleanup);
    require(cleanup.create_layer_mask(), "cannot create mask for layer deletion");
    const auto removed_mask_id = mask(cleanup, "top").id;
    require(cleanup.select("top") && cleanup.remove_layer() && !findAsset(cleanup.document(), removed_mask_id),
            "deleting a layer left its unreferenced mask asset behind");
    require(cleanup.undo() && findRasterAsset(cleanup.document(), removed_mask_id),
            "undo did not restore the deleted layer's mask asset");

    Artwork transformed(temporary.path()); make_layers(transformed);
    auto moved = transformed.document();
    auto& transform = layerProperties(*findLayer(moved, "top")).transform;
    transform.translationX = 4; transform.translationY = 3;
    require(transformed.replace(std::move(moved)) && transformed.create_layer_mask(),
            "cannot create a mask for a transformed layer");
    paint_dark_mask(transformed);
    const auto transformed_frame = renderFrame(transformed.document(), 0);
    require(transformed_frame.ok() && (transformed_frame.pixels.pixels[8 * 32 + 8] & 0xffffffU) != 0xff0000U,
            "mask painting ignored the transformed layer coordinates");

    Artwork budget_limited(temporary.path(), 1); make_layers(budget_limited);
    const auto limited_before = budget_limited.snapshot();
    require(!budget_limited.create_layer_mask() && budget_limited.snapshot() == limited_before && budget_limited.history_bytes() == 0,
            "an over-budget mask changed the document or its history");

    Artwork alpha(temporary.path()); make_layers(alpha);
    auto alpha_document = alpha.document();
    alpha_document.assets.emplace_back(RasterAsset{"alpha-mask", makeRasterLayer(32, 32, 0x80ff0000U)});
    iiSharedCanvas::LayerMask alpha_mask; alpha_mask.assetId = "alpha-mask"; alpha_mask.channel = MaskChannel::Alpha;
    layerProperties(*findLayer(alpha_document, "top")).appearance.rasterMask = alpha_mask;
    require(alpha.replace(std::move(alpha_document)), "cannot stage an alpha-channel mask");
    const auto alpha_before = alpha.snapshot();
    const auto alpha_frame_before = renderFrame(alpha.document(), 0);
    require(alpha.select_layer_mask("top") && alpha.snapshot() == alpha_before,
            "selecting an alpha-channel mask changed the document or failed");
    paint_dark_mask(alpha);
    const auto* painted_alpha_layer = findLayer(alpha.document(), "top");
    require(layerProperties(*painted_alpha_layer).appearance.rasterMask->channel == MaskChannel::Luminance &&
            mask(alpha, "top").pixels.pixels[24 * 32 + 24] == 0xff808080U &&
            mask(alpha, "top").pixels.pixels[8 * 32 + 8] != 0xff808080U,
            "alpha-channel conversion did not preserve unpainted coverage or apply the stroke");
    const auto alpha_frame_after = renderFrame(alpha.document(), 0);
    require(alpha_frame_before.ok() && alpha_frame_after.ok() &&
            alpha_frame_before.pixels.pixels[24 * 32 + 24] == alpha_frame_after.pixels.pixels[24 * 32 + 24] &&
            findRasterAsset(alpha.document(), "top-pixels")->pixels.pixels == content_before,
            "alpha mask editing changed unrelated appearance or content");
    require(alpha.undo() && alpha.snapshot() == alpha_before,
            "undo did not restore the original alpha-channel mask exactly");

    Artwork sender(temporary.path()), receiver(temporary.path()); make_layers(sender);
    require(receiver.receive(sender.snapshot()), "cannot initialize mask collaboration fixture");
    DocumentChange change;
    sender.document_changed = [&](const DocumentChange& event) { if (event.edit) change = event; };
    const auto replicate = [&] {
        require(change.edit && !change.edit->empty(), "mask edit did not emit a durable event");
        const std::string bytes(change.edit->begin(), change.edit->end());
        require(receiver.receive_edit(bytes) && receiver.snapshot() == sender.snapshot(),
                "mask or clipping event diverged between documents");
        change = {};
    };
    require(sender.create_layer_mask(), "cannot create collaborative mask"); replicate();
    paint_dark_mask(sender); replicate();
    require(sender.toggle_clipping_mask(), "cannot create collaborative clipping"); replicate();
    require(sender.undo(), "cannot undo collaborative clipping"); replicate();
    std::cout << "mask workflow passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

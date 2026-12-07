#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Each fixture owns its temporary document. The test observes only public
// document and history state and does not open an application window.
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

Document fixture() {
    Document doc; doc.extent = {4, 1};
    auto pixels = makeRasterLayer(4, 1, 0xff112233U);
    pixels.pixels[1] = 0x80112233U; pixels.pixels[2] = 0xc0112233U;
    auto mask_pixels = makeRasterLayer(3, 1, 0xffffffffU);
    mask_pixels.pixels[1] = 0xff808080U; mask_pixels.pixels[2] = 0xff000000U;
    doc.assets.emplace_back(RasterAsset{"shared-pixels", std::move(pixels)});
    doc.assets.emplace_back(RasterAsset{"shared-mask", std::move(mask_pixels)});
    LayerMask descriptor; descriptor.assetId = "shared-mask";
    descriptor.transform.translationX = 1; descriptor.outsideCoverage = 1;
    LayerProperties bottom{"bottom", "Other"}, top{"top", "Selected"};
    bottom.appearance.rasterMask = descriptor; top.appearance.rasterMask = descriptor;
    doc.layers.emplace_back(StaticBitmapLayer{std::move(bottom), StaticSource{"shared-pixels"}});
    doc.layers.emplace_back(StaticBitmapLayer{std::move(top), StaticSource{"shared-pixels"}});
    return doc;
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create mask apply fixture");
    Artwork art(directory.path());
    check(art.replace(fixture()) && art.select("top") &&
          art.set_selection(SelectionGeometry::Rectangle, {0, 0}, {1, 1}),
          "cannot prepare masked layer");
    const auto before = art.snapshot();
    const auto selection = art.selection_mask_handle();
    check(art.apply_layer_mask(), "cannot apply a layer mask");
    const auto* top = findLayer(art.document(), "top");
    const auto* bottom = findLayer(art.document(), "bottom");
    check(top && bottom && !layerProperties(*top).appearance.rasterMask &&
          layerProperties(*bottom).appearance.rasterMask && art.selection_mask_handle() == selection,
          "applying a mask changed selection or another layer");
    const auto* source = staticLayerSource(*top);
    const auto* changed = source ? findRasterAsset(art.document(), source->assetId) : nullptr;
    const auto* original = findRasterAsset(art.document(), "shared-pixels");
    check(changed && original && source->assetId != "shared-pixels" &&
          changed->pixels.pixels == std::vector<std::uint32_t>{0xff112233U, 0x80112233U,
                                                               0x60112233U, 0x00112233U} &&
          original->pixels.pixels[2] == 0xc0112233U && findRasterAsset(art.document(), "shared-mask"),
          "mask coverage, translation, outside value or shared assets were not preserved");
    const auto after = art.snapshot();
    check(art.undo() && art.snapshot() == before && art.selection_mask_handle() == selection &&
          art.redo() && art.snapshot() == after,
          "applying the mask was not one reversible edit");
    const auto revision = art.revision();
    check(!art.apply_layer_mask() && art.snapshot() == after && art.revision() == revision,
          "a missing mask changed the document");

    // An unlinked mask is positioned in document space. Density and
    // inversion apply after reading its alpha channel, including outside.
    auto unlinked_doc = fixture();
    auto& unlinked_properties = layerProperties(*findLayer(unlinked_doc, "top"));
    unlinked_properties.transform.translationX = 2;
    auto& unlinked_mask = *unlinked_properties.appearance.rasterMask;
    unlinked_mask.linkedToLayer = false; unlinked_mask.transform.translationX = 3;
    unlinked_mask.channel = MaskChannel::Alpha; unlinked_mask.inverted = true; unlinked_mask.density = .5;
    findRasterAsset(unlinked_doc, "shared-mask")->pixels.pixels = {0x80ffffffU, 0xffffffffU, 0x00ffffffU};
    Artwork unlinked(directory.path());
    check(unlinked.replace(std::move(unlinked_doc)) && unlinked.select("top") &&
          unlinked.select_layer_mask("top"), "cannot prepare the unlinked mask fixture");
    const auto unlinked_before = unlinked.snapshot();
    check(unlinked.apply_layer_mask() && !unlinked.layer_mask_selected(), "cannot apply an active unlinked mask");
    const auto* unlinked_source = staticLayerSource(*findLayer(unlinked.document(), "top"));
    const auto* unlinked_pixels = unlinked_source ? findRasterAsset(unlinked.document(), unlinked_source->assetId) : nullptr;
    check(unlinked_pixels && unlinked_pixels->pixels.pixels ==
          std::vector<std::uint32_t>{0x80112233U, 0x60112233U, 0x60112233U, 0xff112233U},
          "alpha channel, unlinked coordinates, inversion or density was ignored");
    check(unlinked.undo() && unlinked.snapshot() == unlinked_before,
          "unlinked mask application was not reversible");

    // Independent working sessions may begin from the same document and
    // select either the same or different layers before edits are exchanged.
    Artwork first(directory.path()), second(directory.path()), third(directory.path());
    check(first.replace(fixture()) && first.select("top") &&
          second.replace(fixture()) && second.select("bottom") &&
          third.replace(fixture()) && third.select("top") &&
          first.apply_layer_mask() && second.apply_layer_mask() && third.apply_layer_mask(),
          "cannot apply masks in independent sessions");
    const auto first_id = staticLayerSource(*findLayer(first.document(), "top"))->assetId;
    const auto second_id = staticLayerSource(*findLayer(second.document(), "bottom"))->assetId;
    const auto third_id = staticLayerSource(*findLayer(third.document(), "top"))->assetId;
    check(first_id != second_id && first_id != third_id && second_id != third_id,
          "independent sessions received the same replacement asset identity");
    check(first.undo() && first.apply_layer_mask(), "cannot reapply a mask after undo");
    const auto reapplied_id = staticLayerSource(*findLayer(first.document(), "top"))->assetId;
    check(reapplied_id != first_id, "a later edit reused a retired replacement asset identity");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("top", LayerLock::Pixels);
    Artwork locked(directory.path());
    check(locked.replace(std::move(locked_doc)) && locked.select("top"), "cannot prepare a locked layer");
    const auto locked_before = locked.snapshot(); const auto locked_revision = locked.revision();
    check(!locked.apply_layer_mask() && locked.snapshot() == locked_before && locked.revision() == locked_revision,
          "applying a mask changed a locked layer");

    // A disabled, feathered mask is explicitly applied to each animated
    // bitmap frame. Compare rendered output with the same mask enabled on an
    // untouched source, including a held keyframe between two authored frames.
    Document animated; animated.extent = {4, 1}; animated.timeline.frameCount = 3;
    animated.assets.emplace_back(RasterAsset{"frame-a", makeRasterLayer(4, 1, 0xffc02010U)});
    animated.assets.emplace_back(RasterAsset{"frame-b", makeRasterLayer(4, 1, 0xff20c010U)});
    auto coverage = makeRasterLayer(4, 1, 0xffffffffU);
    coverage.pixels = {0xff000000U, 0xff808080U, 0xffffffffU, 0xffffffffU};
    animated.assets.emplace_back(RasterAsset{"animated-mask", std::move(coverage)});
    LayerProperties animated_properties{"animated", "Animated"};
    LayerMask animated_mask; animated_mask.assetId = "animated-mask";
    animated_mask.enabled = false; animated_mask.featherRadius = .5;
    animated_properties.appearance.rasterMask = animated_mask;
    DynamicBitmapContent animated_content; animated_content.frameIndices = {0, 2};
    animated.layers.emplace_back(DynamicBitmapLayer{std::move(animated_properties), std::move(animated_content)});
    animated.frames = {{0, {{"animated", "frame-a"}}}, {2, {{"animated", "frame-b"}}}};
    auto enabled_reference = animated;
    layerProperties(enabled_reference.layers.front()).appearance.rasterMask->enabled = true;
    std::vector<RasterLayer> expected_frames;
    for (FrameIndex frame = 0; frame < 3; ++frame) {
        const auto rendered = renderFrame(enabled_reference, frame);
        check(rendered.ok(), "cannot render the animated mask reference");
        expected_frames.push_back(rendered.pixels);
    }
    Artwork animated_art(directory.path());
    check(animated_art.replace(std::move(animated)) && animated_art.select("animated"),
          "cannot prepare an animated masked layer");
    const auto animated_before = animated_art.snapshot();
    check(animated_art.apply_layer_mask(), "cannot apply a feathered animated mask");
    check(!layerProperties(*findLayer(animated_art.document(), "animated")).appearance.rasterMask,
          "the applied animated mask remained attached");
    for (FrameIndex frame = 0; frame < 3; ++frame) {
        const auto rendered = renderFrame(animated_art.document(), frame);
        check(rendered.ok() && rendered.pixels.pixels == expected_frames[frame].pixels,
              "animated mask application changed a rendered frame");
    }
    const auto animated_after = animated_art.snapshot();
    check(animated_art.undo() && animated_art.snapshot() == animated_before &&
          animated_art.redo() && animated_art.snapshot() == animated_after,
          "animated mask application was not one reversible edit");
    std::cout << "LAYER_MASK_APPLY_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

// The test owns both layers and the assets. Vector geometry is shared, and a
// second mask exercises the ordered-stack case without any operating-system UI.
Document fixture() {
    Document document; document.extent = {8, 8};
    document.assets.emplace_back(RasterAsset{"content", makeRasterLayer(8, 8, 0xffcd4821U)});
    auto existing_pixels = makeRasterLayer(4, 4, 0xffffffffU);
    existing_pixels.pixels[5] = 0x60ffffffU;
    document.assets.emplace_back(RasterAsset{"existing", std::move(existing_pixels)});
    VectorPath path;
    path.commands = {MoveTo{{.5, .5}}, iiSharedCanvas::LineTo{{3.5, .5}},
                     iiSharedCanvas::LineTo{{3.5, 3.5}}, iiSharedCanvas::LineTo{{.5, 3.5}}, ClosePath{}};
    path.fill = SolidPaint{0x115a3a1aU};
    document.assets.emplace_back(VectorAsset{"shared-vector", {4, 4}, {std::move(path)}});
    LayerMask mask; mask.assetId = "shared-vector"; mask.channel = MaskChannel::Alpha;
    mask.density = .75; mask.featherRadius = .5; mask.outsideCoverage = .25;
    mask.transform.translationX = 1; mask.transform.translationY = 1;
    StaticBitmapLayer first{{"first", "First"}, StaticSource{"content"}};
    first.properties.appearance.vectorMask = mask;
    StaticBitmapLayer second = first; second.properties.id = "second"; second.properties.name = "Second";
    second.properties.visible = false;
    LayerMask existing; existing.assetId = "existing"; existing.channel = MaskChannel::Alpha;
    second.properties.appearance.rasterMask = existing;
    second.properties.appearance.maskStack.push_back({"prior", "Prior", existing, MaskCombineMode::Subtract});
    document.layers.emplace_back(std::move(first)); document.layers.emplace_back(std::move(second));
    return document;
}
}

int main(int argc, char** argv) try {
    require(argc == 2, "An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    require(temporary.isValid(), "Cannot allocate isolated resources");
    Artwork art(temporary.path());
    require(art.replace(fixture()) && art.select("first"), "Cannot prepare the vector-mask fixture");
    RasterMask selected{{8, 8}, std::vector<std::uint8_t>(64, 0)}; selected.alpha[5] = 255;
    require(art.apply_selection_mask(std::move(selected)), "Cannot prepare the pixel selection");
    const auto selection = art.selection_mask_handle();
    const auto before = art.snapshot(); const auto rendered_before = renderFrame(art.document(), 0);
    require(rendered_before.ok() && art.rasterize_selected_vector_masks(), "Cannot rasterize the selected vector mask");
    const auto* first = findLayer(art.document(), "first");
    require(first && !layerProperties(*first).appearance.vectorMask && layerProperties(*first).appearance.rasterMask &&
            findVectorAsset(art.document(), "shared-vector") && art.selection_mask_handle() == selection,
            "Rasterization changed shared geometry, layer type or pixel selection");
    const auto rendered_after = renderFrame(art.document(), 0);
    require(rendered_after.ok() && rendered_after.pixels.pixels == rendered_before.pixels.pixels,
            "Rasterization changed the mask's visible coverage");
    const auto after = art.snapshot();
    require(art.undo() && art.snapshot() == before && art.can_redo(), "Rasterization was not undoable");
    require(art.redo() && art.snapshot() == after, "Rasterization was not redoable");

    auto stacked_document = fixture();
    layerProperties(stacked_document.layers[0]).visible = false;
    layerProperties(stacked_document.layers[1]).visible = true;
    auto& properties = layerProperties(stacked_document.layers[1]);
    properties.transform.m11 = 0; properties.transform.m12 = 1;
    properties.transform.m21 = -1; properties.transform.m22 = 0; properties.transform.translationX = 8;
    Artwork stacked(temporary.path());
    require(stacked.replace(std::move(stacked_document)) && stacked.select("second"), "Cannot prepare a stacked mask");
    const auto stack_before = renderFrame(stacked.document(), 0);
    require(stack_before.ok() && stacked.rasterize_selected_vector_masks(), "Cannot rasterize a stacked mask");
    const auto& appearance = layerProperties(*findLayer(stacked.document(), "second")).appearance;
    require(appearance.rasterMask && appearance.rasterMask->assetId == "existing" && !appearance.vectorMask &&
            appearance.maskStack.size() == 2 && appearance.maskStack.front().id == "prior" &&
            appearance.maskStack.back().combine == MaskCombineMode::Intersect,
            "Rasterization changed an existing mask or stack order");
    const auto stack_after = renderFrame(stacked.document(), 0);
    require(stack_after.ok() && stack_after.pixels.pixels == stack_before.pixels.pixels,
            "Rasterization changed rotated and stacked mask coverage");

    auto disabled_document = fixture();
    layerProperties(disabled_document.layers[0]).appearance.vectorMask->enabled = false;
    Artwork disabled(temporary.path());
    require(disabled.replace(std::move(disabled_document)) && disabled.select("first"), "Cannot prepare a disabled vector mask");
    const auto disabled_before = renderFrame(disabled.document(), 0);
    require(disabled_before.ok() && disabled.rasterize_selected_vector_masks(), "Cannot rasterize a disabled vector mask");
    const auto& disabled_appearance = layerProperties(*findLayer(disabled.document(), "first")).appearance;
    const auto disabled_after = renderFrame(disabled.document(), 0);
    require(disabled_appearance.rasterMask && !disabled_appearance.rasterMask->enabled && disabled_after.ok() &&
            disabled_after.pixels.pixels == disabled_before.pixels.pixels,
            "Rasterization enabled a disabled mask or changed its coverage");

    auto unlinked_document = fixture();
    auto& unlinked_mask = *layerProperties(unlinked_document.layers[0]).appearance.vectorMask;
    unlinked_mask.channel = MaskChannel::Luminance; unlinked_mask.linkedToLayer = false; unlinked_mask.inverted = true;
    layerProperties(unlinked_document.layers[0]).transform.translationX = 2;
    Artwork unlinked(temporary.path());
    require(unlinked.replace(std::move(unlinked_document)) && unlinked.select("first"), "Cannot prepare an unlinked luminance mask");
    const auto unlinked_before = renderFrame(unlinked.document(), 0);
    require(unlinked_before.ok() && unlinked.rasterize_selected_vector_masks(), "Cannot rasterize an unlinked luminance mask");
    const auto& unlinked_result = layerProperties(*findLayer(unlinked.document(), "first")).appearance.rasterMask;
    const auto unlinked_after = renderFrame(unlinked.document(), 0);
    require(unlinked_result && !unlinked_result->linkedToLayer && unlinked_result->channel == MaskChannel::Luminance &&
            unlinked_result->inverted && unlinked_after.ok() && unlinked_after.pixels.pixels == unlinked_before.pixels.pixels,
            "Rasterization changed unlinked luminance-mask properties or coverage");

    Artwork batch(temporary.path());
    require(batch.replace(fixture()) && batch.select_layers({"first", "second"}, "first"), "Cannot prepare a mask batch");
    const auto batch_before = batch.snapshot();
    require(batch.rasterize_selected_vector_masks() && !findVectorAsset(batch.document(), "shared-vector") &&
            batch.selected_layers() == std::vector<std::string>{"first", "second"},
            "Batch rasterization retained an unused vector or changed selection");
    require(batch.undo() && batch.snapshot() == batch_before, "Mask batch was not one atomic history edit");
    auto rejected_document = fixture();
    require(rejected_document.relations.locks.setLayer("second", LayerLock::All), "Cannot lock the fixture");
    Artwork rejected(temporary.path());
    require(rejected.replace(std::move(rejected_document)) && rejected.select_layers({"first", "second"}, "first"),
            "Cannot prepare the locked mask batch");
    const auto rejected_before = rejected.snapshot();
    require(!rejected.rasterize_selected_vector_masks() && rejected.snapshot() == rejected_before,
            "A locked mask allowed a partial edit");
    auto disabled_stack_document = fixture();
    layerProperties(disabled_stack_document.layers[1]).appearance.maskStackEnabled = false;
    Artwork disabled_stack(temporary.path());
    require(disabled_stack.replace(std::move(disabled_stack_document)) && disabled_stack.select("second"),
            "Cannot prepare the disabled mask stack");
    const auto disabled_stack_before = disabled_stack.snapshot();
    require(!disabled_stack.rasterize_selected_vector_masks() && disabled_stack.snapshot() == disabled_stack_before,
            "A disabled existing mask stack allowed a partial edit");
    std::cout << "VECTOR_MASK_RASTERIZATION_ARTWORK_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

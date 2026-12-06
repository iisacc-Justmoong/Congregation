#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document; document.extent = {8, 8}; document.timeline.frameCount = 6; document.timeline.frameRate = {24, 1};
    document.assets.emplace_back(VideoAsset{"video", {12, 1}, {makeRasterLayer(3, 2, 0xffff0000U), makeRasterLayer(3, 2, 0xff0000ffU)}});
    auto alpha = makeRasterLayer(3, 2, 0xffffffffU); alpha.pixels[0] = 0x80000000U;
    document.assets.emplace_back(RasterAsset{"mask", std::move(alpha)});
    VideoLayer first{{"first", "First"}, StaticSource{"video"}};
    first.properties.frameRange = LayerFrameRange{1, 5}; first.playback.endBehavior = VideoEndBehavior::Hold;
    first.properties.transform.translationX = 2; first.properties.opacity = .75;
    LayerMask mask; mask.assetId = "mask"; mask.channel = MaskChannel::Alpha; mask.linkedToLayer = true;
    mask.outsideCoverage = 0; first.properties.appearance.rasterMask = mask;
    VideoLayer second{{"second", "Second"}, StaticSource{"video"}};
    second.properties.frameRange = LayerFrameRange{1, 5}; second.properties.visible = false;
    second.playback.endBehavior = VideoEndBehavior::Hold;
    document.layers.emplace_back(std::move(first)); document.layers.emplace_back(std::move(second)); return document;
}
}
int main(int argc, char** argv) try {
    require(argc == 2, "An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    require(temporary.isValid(), "Cannot allocate isolated resources");
    Artwork art(temporary.path()); require(art.replace(fixture()) && art.select("first"), "Cannot prepare video fixture");
    RasterMask selection{{8, 8}, std::vector<std::uint8_t>(64, 0)}; selection.alpha[2 * 8 + 2] = 255;
    require(art.apply_selection_mask(std::move(selection)), "Cannot prepare selection");
    const auto selection_handle = art.selection_mask_handle(); const auto before = art.snapshot();
    const auto rendered_before = renderFrame(art.document(), 3); require(rendered_before.ok(), "Cannot render source frame");
    require(art.rasterize_selected_videos(3), "Cannot rasterize the selected video");
    const auto* first = findLayer(art.document(), "first");
    require(first && std::holds_alternative<StaticBitmapLayer>(*first) && findVideoAsset(art.document(), "video") &&
            art.selection_mask_handle() == selection_handle, "The shared source or selection changed");
    const auto& layer = std::get<StaticBitmapLayer>(*first); const auto* raster = findRasterAsset(art.document(), layer.content.assetId);
    require(raster && raster->pixels.pixels == std::vector<std::uint32_t>(6, 0xff0000ffU) &&
            layer.properties.frameRange && layer.properties.frameRange->firstFrame == 1 &&
            layer.properties.appearance.rasterMask && layer.properties.appearance.rasterMask->assetId == "mask",
            "The selected frame, time range or mask was not preserved");
    const auto rendered_after = renderFrame(art.document(), 3);
    require(rendered_after.ok() && rendered_after.pixels.pixels == rendered_before.pixels.pixels,
            "Rasterization moved the masked video image");
    const auto after = art.snapshot(); require(art.undo() && art.snapshot() == before && art.can_redo(), "Undo lost the original video");
    require(!art.rasterize_selected_videos(0) && art.can_redo(), "An invalid frame discarded redo");
    require(art.redo() && art.snapshot() == after, "Redo did not restore the raster image");
    Artwork batch(temporary.path()); require(batch.replace(fixture()) && batch.select_layers({"first", "second"}, "first"), "Cannot prepare batch");
    const auto batch_before = batch.snapshot(); require(batch.rasterize_selected_videos(3), "Cannot rasterize both videos");
    require(std::holds_alternative<StaticBitmapLayer>(*findLayer(batch.document(), "first")) &&
            std::holds_alternative<StaticBitmapLayer>(*findLayer(batch.document(), "second")) && !findVideoAsset(batch.document(), "video") &&
            batch.selected_layers() == std::vector<std::string>{"first", "second"}, "Batch lost selection or retained an unused source");
    require(batch.undo() && batch.snapshot() == batch_before, "Batch rasterization was not atomic");
    auto locked = fixture(); require(locked.relations.locks.setLayer("second", LayerLock::All), "Cannot lock a layer");
    Artwork rejected(temporary.path()); require(rejected.replace(std::move(locked)) && rejected.select_layers({"first", "second"}, "first"), "Cannot prepare locked fixture");
    const auto locked_before = rejected.snapshot(); require(!rejected.rasterize_selected_videos(3) && rejected.snapshot() == locked_before,
            "A locked member allowed partial rasterization");
    Artwork limited(temporary.path(), 128); require(limited.replace(fixture()) && limited.select("first"), "Cannot prepare limited fixture");
    const auto limited_before = limited.snapshot(); require(!limited.rasterize_selected_videos(3) && limited.snapshot() == limited_before,
            "An over-budget video changed the document");
    std::cout << "VIDEO_RASTERIZATION_ARTWORK_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

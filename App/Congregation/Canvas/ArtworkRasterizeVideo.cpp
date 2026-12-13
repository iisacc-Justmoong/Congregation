#include "Artwork.h"
#include "VideoRasterization.h"
#include <iiFileProvider>
#include <algorithm>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
// The transaction owns every detached pixel copy until publication. Properties
// remain layer-local, including linked masks and animated transforms.
struct Replacement final {
    std::string layer_id, original_asset, replacement_asset;
    LayerProperties properties;
    ::RasterLayer pixels;
    std::optional<ChunkedRasterAsset> chunks;
};
}

bool Artwork::rasterize_selected_videos(iiSharedCanvas::FrameIndex frame) {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before rasterizing videos");
    if (selected_nodes_include_group()) return fail("Select individual video layers before rasterizing");
    if (layer_mask_selected()) return fail("Select layer content before rasterizing videos");
    try {
        const auto selected = selected_layers();
        // Bound both output copies and the source payload that may enter undo
        // history, even when a shared video would remain in the document.
        constexpr std::size_t maximum_pixels = 64ULL * 1024 * 1024;
        constexpr std::size_t maximum_layers = 1024, maximum_source_frames = 200'000;
        auto prepared = prepare_video_rasterization({draft_, selected, frame,
            std::min(maximum_pixels, history_budget_ / 8), history_budget_ / 2,
            maximum_layers, maximum_source_frames});
        if (!prepared) return fail(prepared.error());
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session = iiFileProvider::native::sha256(path_text(recovery_));
        std::size_t next_identity = 0;
        std::set<std::string> allocated, originals;
        std::vector<Replacement> replacements; replacements.reserve(prepared->size());
        for (auto& item : *prepared) {
            const auto* layer = findLayer(draft_, item.layer_id);
            const auto* video = layer ? std::get_if<VideoLayer>(layer) : nullptr;
            const auto* dynamic = layer ? std::get_if<DynamicBitmapLayer>(layer) : nullptr;
            if (!video && !dynamic) return fail("The selected video changed before rasterization");
            std::string asset;
            while (next_identity < 65536) {
                auto candidate = std::string("rasterized-video-") + session + "-" +
                                 std::to_string(file_.revision()) + "-" + std::to_string(next_identity++);
                if (!findAsset(draft_, candidate) && !findAudioAsset(draft_, candidate) &&
                    allocated.insert(candidate).second) { asset = std::move(candidate); break; }
            }
            if (asset.empty()) return fail("Cannot allocate a unique raster asset identity");
            originals.insert(item.source_asset);
#if CONGREGATION_LAYER_SLICE_API
            if (video) for (const auto& frame:video->playback.editedFrames) originals.insert(frame.assetId);
            if (dynamic) for (const auto& frame:dynamic->originalFrames) originals.insert(frame.assetId);
            if (dynamic && dynamic->sourceFootage) for (const auto& id:dynamic->sourceFootage->frames) originals.insert(id);
#endif
            if (dynamic) for (const auto& owner:draft_.frames) for (const auto& key:owner.keyframes)
                if (key.layerId==item.layer_id) originals.insert(key.assetId);
            replacements.push_back({item.layer_id, item.source_asset, std::move(asset),
                                    layerProperties(*layer), std::move(item.pixels),std::move(item.chunks)});
        }
        return edit([&](DocumentEditor& editor) {
            for (auto& replacement : replacements) {
                bool inserted=false;
                if (replacement.chunks) {
                    replacement.chunks->id=replacement.replacement_asset;
                    inserted=editor.insertChunkedRasterAsset(std::move(*replacement.chunks)).ok();
                } else inserted=editor.insertRasterAsset(replacement.replacement_asset,std::move(replacement.pixels)).ok();
                if (!inserted || !editor.replaceLayer(replacement.layer_id,
                        StaticBitmapLayer{std::move(replacement.properties), StaticSource{replacement.replacement_asset}}).ok())
                    return false;
            }
            // Other layers and mask references retain ownership of shared video.
            for (const auto& asset : originals)
                if (findAsset(draft_, asset) && assetReferences(draft_, asset).empty() && !editor.removeAsset(asset).ok())
                    return false;
            return true;
        });
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to rasterize videos");
    } catch (const std::exception& error) {
        restore_draft(); bind(); return fail(error.what());
    }
}
}

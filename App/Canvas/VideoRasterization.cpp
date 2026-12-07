#include "VideoRasterization.h"
#include <Document/CanvasSampling.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <new>
#include <optional>
#include <set>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
// These are borrowed while preparing; the request owner retains the document.
struct Candidate final {
    std::string layer, asset;
    const ::RasterLayer* pixels = nullptr;
    const ChunkedRasterAsset* chunks = nullptr;
    int blank_width=0,blank_height=0;
};

// Validate dimensions before any copied storage or history payload is created.
std::optional<std::size_t> pixel_count(const ::RasterLayer& value) noexcept {
    if (value.width <= 0 || value.height <= 0) return {};
    const auto width = static_cast<std::size_t>(value.width), height = static_cast<std::size_t>(value.height);
    if (height > std::numeric_limits<std::size_t>::max() / width) return {};
    const auto count = width * height;
    if (count != value.pixels.size()) return {};
    return count;
}
}
std::expected<std::vector<RasterizedVideo>, std::string>
prepare_video_rasterization(const VideoRasterizationRequest& request) {
    if (request.layer_ids.empty() || request.maximum_layers == 0 ||
        request.layer_ids.size() > request.maximum_layers || request.maximum_pixels == 0 ||
        request.maximum_history_bytes == 0 || request.maximum_source_frames == 0 ||
        request.frame >= request.document.timeline.frameCount)
        return std::unexpected("Select video layers and provide a valid frame and work limits");
    try {
        std::set<std::string> layers, assets;
        std::vector<Candidate> candidates; candidates.reserve(request.layer_ids.size());
        std::size_t remaining_pixels = request.maximum_pixels, remaining_bytes = request.maximum_history_bytes;
        std::size_t remaining_frames = request.maximum_source_frames;
        const auto charge = [&](std::size_t pixels) {
            if (pixels > remaining_bytes / sizeof(std::uint32_t)) return false;
            remaining_bytes -= pixels * sizeof(std::uint32_t); return true;
        };
        const auto sparse_pixels=[&](const ChunkedRasterAsset& value)->std::optional<std::size_t> {
            std::size_t total=0;
            for (const auto& chunk:value.chunks) {
                const auto count=pixel_count(chunk.pixels);
                if (!count || *count>std::numeric_limits<std::size_t>::max()-total) return {};
                total+=*count;
            }
            return total;
        };
        for (const auto& id : request.layer_ids) {
            if (id.empty() || !layers.insert(id).second) return std::unexpected("Video layer identities must be unique");
            const auto* layer = findLayer(request.document, id);
            const auto* video = layer ? std::get_if<VideoLayer>(layer) : nullptr;
            const auto* dynamic = layer ? std::get_if<DynamicBitmapLayer>(layer) : nullptr;
#if CONGREGATION_LAYER_SLICE_API
            const bool dynamic_video=dynamic && !dynamic->originalFrames.empty();
#else
            const bool dynamic_video=false;
#endif
            if ((!video && !dynamic_video) || request.document.relations.locks.effective(request.document, id) != LayerLock::None)
                return std::unexpected("Each selected layer must be an unlocked video");
            const auto& properties = layerProperties(*layer); const auto& t = properties.transform;
            if (!std::isfinite(properties.opacity) || !std::isfinite(t.m11) || !std::isfinite(t.m12) ||
                !std::isfinite(t.m21) || !std::isfinite(t.m22) || !std::isfinite(t.translationX) ||
                !std::isfinite(t.translationY) ||
                (properties.artboardId && !findArtboard(request.document, *properties.artboardId)))
                return std::unexpected("The video layer transform or artboard is invalid");
            if (dynamic_video) {
                const auto* current=resolveAssetAt(request.document,*layer,request.frame);
                const auto* raster=current ? std::get_if<RasterAsset>(current) : nullptr;
                const auto* sparse=current ? std::get_if<ChunkedRasterAsset>(current) : nullptr;
                if (!raster && !sparse) return std::unexpected("The video has no bitmap at the requested frame");
                std::set<std::string> references;
#if CONGREGATION_LAYER_SLICE_API
                for (const auto& original:dynamic->originalFrames) references.insert(original.assetId);
                if (dynamic->sourceFootage) for (const auto& original:dynamic->sourceFootage->frames) references.insert(original);
#endif
                for (const auto& owner:request.document.frames) for (const auto& key:owner.keyframes)
                    if (key.layerId==id) references.insert(key.assetId);
                for (const auto& reference:references) if (assets.insert(reference).second) {
                    const auto* original=findAsset(request.document,reference);
                    const auto* dense=original ? std::get_if<RasterAsset>(original) : nullptr;
                    const auto* chunks=original ? std::get_if<ChunkedRasterAsset>(original) : nullptr;
                    const auto count=dense ? pixel_count(dense->pixels) : chunks ? sparse_pixels(*chunks) : std::nullopt;
                    if (!remaining_frames || !count || !charge(*count))
                        return std::unexpected("Video history exceeds its frame or byte limit");
                    --remaining_frames;
                }
                const auto count=raster ? pixel_count(raster->pixels) : sparse_pixels(*sparse);
                if (!count || *count>remaining_pixels || !charge(*count))
                    return std::unexpected("Video output exceeds its pixel or history limit");
                remaining_pixels-=*count;
                candidates.push_back({id,assetId(*current),raster ? &raster->pixels : nullptr,sparse});
                continue;
            }
            const auto* source = std::get_if<StaticSource>(&video->source);
            const auto* asset = source ? findVideoAsset(request.document, source->assetId) : nullptr;
            const auto* pixels = resolveVideoFrameAt(request.document, *video, request.frame);
            const auto range=properties.frameRange.value_or(LayerFrameRange{0,request.document.timeline.frameCount-1});
            if (!source || !asset || asset->frames.empty() || request.frame<range.firstFrame || request.frame>range.lastFrame)
                return std::unexpected("The video has no image at the requested frame");
            if (assets.insert(source->assetId).second) {
                if (asset->frames.size() > remaining_frames) return std::unexpected("Video history exceeds the frame limit");
                remaining_frames -= asset->frames.size();
                for (const auto& source_frame : asset->frames) {
                    const auto count = pixel_count(source_frame);
                    if (!count || !charge(*count)) return std::unexpected("Video history exceeds its byte limit or has malformed pixels");
                }
            }
#if CONGREGATION_LAYER_SLICE_API
            for (const auto& edited:video->playback.editedFrames) if (assets.insert(edited.assetId).second) {
                const auto* raster=findRasterAsset(request.document,edited.assetId);
                const auto count=raster ? pixel_count(raster->pixels) : std::nullopt;
                if (!remaining_frames || !count || !charge(*count))
                    return std::unexpected("Edited video history exceeds its work budget");
                --remaining_frames;
            }
#endif
            const auto& output=pixels ? *pixels : asset->frames.front();
            const auto count = pixel_count(output);
            if (!count || *count > remaining_pixels || !charge(*count))
                return std::unexpected("Video output exceeds its pixel or history limit");
            remaining_pixels -= *count;
            candidates.push_back({id,source->assetId,pixels,nullptr,pixels ? 0 : output.width,pixels ? 0 : output.height});
        }
        // Copies are made only after every source, lock and budget was checked.
        std::vector<RasterizedVideo> result; result.reserve(candidates.size());
        for (const auto& candidate : candidates) {
            RasterizedVideo output;output.layer_id=candidate.layer;output.source_asset=candidate.asset;
            if (candidate.chunks) output.chunks=*candidate.chunks;
            else if (candidate.pixels) output.pixels=*candidate.pixels;
            else output.pixels=makeRasterLayer(candidate.blank_width,candidate.blank_height,0);
            result.push_back(std::move(output));
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the selected video frames");
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
}

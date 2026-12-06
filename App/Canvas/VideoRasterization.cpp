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
struct Candidate final { std::string layer, asset; const ::RasterLayer* pixels = nullptr; };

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
        for (const auto& id : request.layer_ids) {
            if (id.empty() || !layers.insert(id).second) return std::unexpected("Video layer identities must be unique");
            const auto* layer = findLayer(request.document, id);
            const auto* video = layer ? std::get_if<VideoLayer>(layer) : nullptr;
            if (!video || request.document.relations.locks.effective(request.document, id) != LayerLock::None)
                return std::unexpected("Each selected layer must be an unlocked video");
            const auto& properties = video->properties; const auto& t = properties.transform;
            if (!std::isfinite(properties.opacity) || !std::isfinite(t.m11) || !std::isfinite(t.m12) ||
                !std::isfinite(t.m21) || !std::isfinite(t.m22) || !std::isfinite(t.translationX) ||
                !std::isfinite(t.translationY) ||
                (properties.artboardId && !findArtboard(request.document, *properties.artboardId)))
                return std::unexpected("The video layer transform or artboard is invalid");
            const auto* source = std::get_if<StaticSource>(&video->source);
            const auto* asset = source ? findVideoAsset(request.document, source->assetId) : nullptr;
            const auto* pixels = resolveVideoFrameAt(request.document, *video, request.frame);
            if (!source || !asset || !pixels) return std::unexpected("The video has no image at the requested frame");
            if (assets.insert(source->assetId).second) {
                if (asset->frames.size() > remaining_frames) return std::unexpected("Video history exceeds the frame limit");
                remaining_frames -= asset->frames.size();
                for (const auto& source_frame : asset->frames) {
                    const auto count = pixel_count(source_frame);
                    if (!count || !charge(*count)) return std::unexpected("Video history exceeds its byte limit or has malformed pixels");
                }
            }
            const auto count = pixel_count(*pixels);
            if (!count || *count > remaining_pixels || !charge(*count))
                return std::unexpected("Video output exceeds its pixel or history limit");
            remaining_pixels -= *count;
            candidates.push_back({id, source->assetId, pixels});
        }
        // Copies are made only after every source, lock and budget was checked.
        std::vector<RasterizedVideo> result; result.reserve(candidates.size());
        for (const auto& candidate : candidates)
            result.push_back({candidate.layer, candidate.asset, *candidate.pixels});
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the selected video frames");
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
}

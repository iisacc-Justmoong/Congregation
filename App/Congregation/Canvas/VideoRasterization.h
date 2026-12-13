#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// The document and layer IDs are borrowed only until preparation returns.
// The caller serializes access and explicitly bounds copies and source history.
struct VideoRasterizationRequest final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> layer_ids;
    iiSharedCanvas::FrameIndex frame;
    std::size_t maximum_pixels, maximum_history_bytes, maximum_layers, maximum_source_frames;
};
// Detached pixel content is returned to the caller; it owns no source document.
struct RasterizedVideo final {
    std::string layer_id, source_asset;
    ::RasterLayer pixels;
    // A sparse source retains sparse storage rather than allocating its full
    // canvas. The caller assigns a fresh document-owned identity on publish.
    std::optional<iiSharedCanvas::ChunkedRasterAsset> chunks;
};
// Prepare every selected frame or return an error without mutating inputs.
[[nodiscard]] std::expected<std::vector<RasterizedVideo>, std::string>
prepare_video_rasterization(const VideoRasterizationRequest& request);
}

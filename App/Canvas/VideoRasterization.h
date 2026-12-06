#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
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
};
// Prepare every selected frame or return an error without mutating inputs.
[[nodiscard]] std::expected<std::vector<RasterizedVideo>, std::string>
prepare_video_rasterization(const VideoRasterizationRequest& request);
}

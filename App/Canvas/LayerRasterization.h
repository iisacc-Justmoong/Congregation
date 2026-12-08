#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// Selects content only; masks, layer identity and other appearance are kept.
// `all` is document-wide, while the other modes use the supplied identities.
enum class LayerRasterizationMode { selected, all, fill_content, smart_object, type };

// All limits and inputs belong to the caller. The document remains borrowed
// and immutable for the synchronous preparation; no external resource opens.
struct LayerRasterizationRequest final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> layer_ids;
    iiSharedCanvas::FrameIndex frame;
    LayerRasterizationMode mode;
    std::size_t maximum_pixels, maximum_history_bytes, maximum_layers, maximum_source_frames, maximum_work;
};

// Each detached replacement owns its output and properties. Original assets
// may still be shared; their removal is decided after the entire publication.
struct RasterizedLayerContent final {
    std::string layer_id;
    std::vector<std::string> original_assets;
    iiSharedCanvas::LayerProperties properties;
    ::RasterLayer pixels;
    std::optional<iiSharedCanvas::ChunkedRasterAsset> chunks;
    // Native channels remain attached when a text source is discarded.
    std::shared_ptr<const iiSharedCanvas::NativeRasterColor> native_color;
};

// Prepare a complete, bounded batch without mutating document or history.
// Unsupported content and exceeded limits return an error, never a partial
// batch; the caller controls publication, ownership and concurrent access.
[[nodiscard]] std::expected<std::vector<RasterizedLayerContent>,std::string>
prepare_layer_rasterization(const LayerRasterizationRequest&);
} // namespace congregation::native

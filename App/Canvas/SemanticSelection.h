#pragma once

#include <iiSharedCanvas>
#include <iiVisualCodec/ImageCodec.h>
#include <iiVisualCodec/Vision.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace congregation::native {

// A caller-owned immutable document and explicit work limits define one
// finite frame capture. The document and region remain valid until return;
// scheduling, document synchronization, and model execution belong to the host.
struct SemanticSelectionCaptureRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame = 0;
    iiSharedCanvas::CanvasRegion region;
    std::uint32_t maximum_dimension = 0;
    std::size_t maximum_pixels = 0;
};

// The returned RGBA image and its document-space coordinates own no document,
// native window or model. They can be transferred to a worker independently.
struct SemanticSelectionImage final {
    iiSharedCanvas::CanvasRegion region;
    ii::visual::image::Image image;
};

// Render one bounded visible composite, preserving color and transparency.
// Invalid regions, frames, nested documents, allocations and work limits fail
// without mutating the borrowed input. No filesystem or display is accessed.
[[nodiscard]] std::expected<SemanticSelectionImage, std::string>
capture_semantic_selection(const SemanticSelectionCaptureRequest& request);

// A model's owned result is borrowed until return. The host explicitly picks
// dense or sparse representation according to the document's selection model.
// The pixel budget bounds input and dense output, and the SDK's tile limits
// separately bound sparse coverage storage.
struct SemanticSelectionMaskRequest final {
    iiSharedCanvas::CanvasRegion domain;
    iiSharedCanvas::CanvasRegion region;
    const ii::visual::vision::Mask& result;
    bool tiled = false;
    std::size_t maximum_pixels = 0;
    iiSharedCanvas::TiledMaskLimits tile_limits{};
};

// Exactly one detached coverage representation is present on success.
struct SemanticSelectionMask final {
    std::optional<iiSharedCanvas::RasterMask> dense;
    std::optional<iiSharedCanvas::TiledMask> tiled;
};

// Map source-sized model coverage into document coordinates. Empty, malformed,
// out-of-domain or over-budget results fail without altering caller data.
// The host publishes the returned mask and owns undo/redo and staleness checks.
[[nodiscard]] std::expected<SemanticSelectionMask, std::string>
plan_semantic_mask(const SemanticSelectionMaskRequest& request);

} // namespace congregation::native

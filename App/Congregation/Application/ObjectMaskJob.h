#pragma once

#include <iiSharedCanvas>
#include <iiVisualCodec/Vision.h>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace congregation::native {

// The caller owns and synchronizes the immutable snapshot, model directory
// and cancellation state through this synchronous call. All resource limits
// are explicit and no window, live document or history is retained.
struct ObjectMaskJobRequest final {
    const iiSharedCanvas::Document& document;
    std::string_view layer_id;
    iiSharedCanvas::FrameIndex frame = 0;
    iiSharedCanvas::CanvasRegion region;
    std::filesystem::path model_directory;
    ii::visual::vision::Limits limits{};
    iiSharedCanvas::TiledMaskLimits tile_limits{};
    std::stop_token stop;
};

// The relationship snapshot owns each independent mask. Zero objects is a
// successful unchanged plan. The document owner must check its ticket and
// commit a nonempty plan as a single history transaction on its own thread.
struct ObjectMaskJobResult final {
    iiSharedCanvas::SelectionLayerRelations relations;
    std::size_t object_count = 0;
};

// Capture only the selected layer, verify the explicit local model, execute
// actual instance inference and build a detached group plan. Cancellation,
// malformed inputs, failed model inference and exhausted limits never publish
// partial results or modify the borrowed document.
[[nodiscard]] std::expected<ObjectMaskJobResult,std::string>
execute_object_mask_job(const ObjectMaskJobRequest& request);

} // namespace congregation::native

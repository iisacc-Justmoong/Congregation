#pragma once

#include <Document/LayerLayout.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// Immediate Photoshop-style commands; names describe the edge or center to
// align or distribute, and do not encode a UI or a document lifetime.
enum class LayerLayoutCommand {
    align_top, align_vertical_centers, align_bottom,
    align_left, align_horizontal_centers, align_right,
    distribute_top, distribute_vertical_centers, distribute_bottom,
    distribute_left, distribute_horizontal_centers, distribute_right,
    distribute_horizontal_gaps, distribute_vertical_gaps
};

// Plan offsets against borrowed immutable document state. The caller owns the
// returned offsets and must apply them atomically to the same document; this
// function has no file, UI, history or global authority. A reference selection
// supplies a half-open document-space rectangle for alignment. Work is bounded
// by max_pixels across all sources. Unsupported content and invalid requests
// return an error without publishing a partial plan. Callers serialize access
// to document storage while this function runs.
[[nodiscard]] std::expected<std::vector<iiSharedCanvas::LayerOffset>, std::string>
plan_layer_layout(const iiSharedCanvas::Document& document,
                  std::span<const std::string> selected,
                  iiSharedCanvas::FrameIndex frame,
                  std::optional<iiSharedCanvas::CanvasRegion> reference,
                  LayerLayoutCommand command, std::uint64_t max_pixels);
} // namespace congregation::native

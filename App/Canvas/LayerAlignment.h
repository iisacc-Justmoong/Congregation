#pragma once

#include <Document/LayerLayout.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

// Align one selected group as a rigid object to an explicit pixel-selection
// boundary. The borrowed selection must still contain exactly its descendants.
// The returned layer offsets have equal displacement, including hidden members;
// a document-space group mask or an external link cannot be moved safely here
// and is rejected before publication. The caller owns the work budget and must
// apply the complete result atomically against the same unchanged document.
[[nodiscard]] std::expected<std::vector<iiSharedCanvas::LayerOffset>, std::string>
plan_group_alignment(const iiSharedCanvas::Document& document,
                     std::span<const std::string> selected, std::string_view group_id,
                     iiSharedCanvas::FrameIndex frame, iiSharedCanvas::CanvasRegion reference,
                     LayerLayoutCommand command, std::uint64_t max_pixels);

// A logical row may be a layer or an entire group. The plan contains the
// resulting document-space displacement for every affected descendant,
// linked layer and group; callers must apply both lists in one transaction.
// Borrowed input stays immutable for this call, and the returned values own
// their identities. Conflicting linked displacements and exhausted work
// budgets are rejected without changing the document.
struct NodeLayoutPlan final {
    std::vector<iiSharedCanvas::LayerOffset> layers;
    std::vector<iiSharedCanvas::LayerOffset> groups;
};
[[nodiscard]] std::expected<NodeLayoutPlan, std::string>
plan_node_layout(const iiSharedCanvas::Document& document,
                 std::span<const std::string> selected_nodes,
                 iiSharedCanvas::FrameIndex frame,
                 std::optional<iiSharedCanvas::CanvasRegion> reference,
                 LayerLayoutCommand command, std::uint64_t max_pixels);
} // namespace congregation::native

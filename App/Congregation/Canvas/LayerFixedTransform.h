#pragma once

#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// The menu only offers quarter turns and reflections; interactive transforms
// are separate workflows. Document coordinates use a downward-positive y axis.
enum class FixedLayerTransform {
    rotate_180, rotate_clockwise, rotate_counterclockwise, flip_horizontal, flip_vertical
};

// A detached, caller-owned document update. It contains no borrowed data and
// must be applied only to the same serialized document used for planning.
struct FixedLayerTransformChange final {
    std::string layer;
    ::AffineTransform transform;
};
struct FixedLayerTransformPlan final {
    std::vector<FixedLayerTransformChange> changes;
    // The same document-space transform is also applied to any selected
    // group's retained mask. It owns no references to the planned document.
    ::AffineTransform world;
};

// Calculate the union of selected content in world coordinates, then compose
// one fixed transform around its center. The borrowed document and identifiers
// are read only for this call; callers serialize access and validate the edit
// transaction. Unsupported content and work-budget exhaustion return an error
// without side effects. The function accesses no external resources.
[[nodiscard]] std::expected<FixedLayerTransformPlan, std::string>
plan_fixed_layer_transform(const iiSharedCanvas::Document& document,
                           std::span<const std::string> selected,
                           iiSharedCanvas::FrameIndex frame,
                           FixedLayerTransform operation,
                           std::uint64_t max_pixels);
} // namespace congregation::native

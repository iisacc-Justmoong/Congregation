#pragma once
#include <iiSharedCanvas>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// Detached grouping result. Layer IDs are bottom-to-top, and relationships
// are caller-owned values. The input document is never mutated or retained.
struct LayerGroupingPlan final {
    std::vector<std::string> order;
    iiSharedCanvas::SelectionLayerRelations relations;
};

// Plan a new pass-through group for direct sibling visual layers. The caller
// supplies a unique identity and name, owns all data, and serializes document
// access. Noncontiguous layers become adjacent at the topmost selected layer;
// selected and unselected relative order are stable. Invalid relationships,
// structural locks, differing scopes, clipping and allocation failure return
// an error without changing the borrowed source. The owner must validate and
// publish the order and relations as one undoable transaction.
[[nodiscard]] std::expected<LayerGroupingPlan, std::string> plan_layer_group(
    const iiSharedCanvas::Document&, std::span<const std::string> selected,
    std::string group_id, std::string name);

// Plan removal of one group while keeping its direct layers and nested groups.
// Hidden, isolated, locked or clipping-dependent groups are rejected until
// their presentation and inherited policy can be preserved. Empty groups are
// valid structural values.
// The source remains borrowed and immutable, including on allocation failure.
[[nodiscard]] std::expected<LayerGroupingPlan, std::string> plan_layer_ungroup(
    const iiSharedCanvas::Document&, std::string_view group_id);

// Plan moving one direct sibling into an existing group without changing the
// layer stack. The caller owns and serializes the borrowed document and must
// publish the returned relations as one history transaction. Structural locks,
// clipping dependencies and invalid or noncontiguous membership are rejected;
// the input and its immutable group-mask coverage are never modified.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations, std::string>
plan_layer_into_group(const iiSharedCanvas::Document&, std::string_view layer_id,
                      std::string_view group_id);
} // namespace congregation::native

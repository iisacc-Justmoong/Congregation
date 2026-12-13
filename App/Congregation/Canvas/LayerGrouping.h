#pragma once
#include <iiSharedCanvas>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace congregation::native {
// Detached grouping result. Layer IDs are bottom-to-top, and relationships
// are caller-owned values. The input document is never mutated or retained.
struct LayerGroupingPlan final {
    std::vector<std::string> order;
    iiSharedCanvas::SelectionLayerRelations relations;
    // A single direct layer can inherit its former group's document-space
    // mask without changing the compositing boundary. Publication owns the
    // conversion to an independent raster mask and the enclosing history.
    std::optional<std::pair<std::string,iiSharedCanvas::LayerGroupMask>> transferred_mask;
    // Direct children inherit a removed hidden group's visibility. The caller
    // publishes these changes with the relationships in the same history item.
    std::vector<std::string> hidden_layers;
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

// Group selected sibling rows, treating each nested group as one indivisible
// object. The source is borrowed and unchanged; order and relations must be
// installed atomically. Locks, clipping bases, anchors and ownership are
// checked before returning a plan. Selection identities must be distinct.
[[nodiscard]] std::expected<LayerGroupingPlan, std::string> plan_layer_nodes_group(
    const iiSharedCanvas::Document&, std::span<const std::string> selected,
    std::string group_id, std::string name);

// Preserve hidden-group presentation by transferring visibility to direct
// children before removing the group. Other appearance and clipping rules
// match the legacy planner; the document owner publishes the complete plan.
[[nodiscard]] std::expected<LayerGroupingPlan, std::string> plan_layer_node_ungroup(
    const iiSharedCanvas::Document&, std::string_view group_id,
    bool discard_group_properties=false, bool preserve_clipping=true);

// Plan removal of one group while keeping its direct layers and nested groups.
// Hidden, isolated, locked or clipping-dependent groups are rejected until
// their presentation and inherited policy can be preserved. A mask moves to
// the sole unmasked direct child group or to a suitable sole visual layer;
// other masked layouts are rejected without discarding their coverage. Empty unmasked
// groups are valid structural values.
// Explicitly discarding group properties also permits hidden, isolated or
// multiply masked groups: the owner must first obtain the user's consent.
// The source remains borrowed and immutable, including on allocation failure.
[[nodiscard]] std::expected<LayerGroupingPlan, std::string> plan_layer_ungroup(
    const iiSharedCanvas::Document&, std::string_view group_id,bool discard_group_properties=false,
    bool preserve_clipping=false);

// Plan moving one direct sibling into an existing group without changing the
// layer stack. The caller owns and serializes the borrowed document and must
// publish the returned relations as one history transaction. Structural locks,
// clipping dependencies and invalid or noncontiguous membership are rejected;
// the input and its immutable group-mask coverage are never modified.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations, std::string>
plan_layer_into_group(const iiSharedCanvas::Document&, std::string_view layer_id,
                      std::string_view group_id);
} // namespace congregation::native

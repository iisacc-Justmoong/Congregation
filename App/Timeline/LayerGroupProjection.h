#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace iiSharedCanvas { struct Document; }
namespace congregation::native {
// One detached presentation row. Group and layer IDs are distinct in a valid
// document; parent and depth describe the group hierarchy, not ownership.
struct LayerGroupRow final {
    std::string id, parent_id;
    std::size_t depth = 0;
    bool group = false;
    friend bool operator==(const LayerGroupRow&, const LayerGroupRow&) = default;
};

// Project a validated document into top-to-bottom panel order. A group's row
// precedes its descendants; a caller-owned set of collapsed IDs suppresses the
// descendant rows without changing the document. As the document has no stack
// position for empty groups, an optional same-parent layer anchor places them
// immediately above that layer; otherwise they follow nonempty siblings in
// definition order. A group's real descendants always define its stack rank.
// All returned data is owned; this function retains no document references and
// has no effects. The caller serializes concurrent access to its input values.
[[nodiscard]] std::vector<LayerGroupRow> project_layer_group_rows(
    const iiSharedCanvas::Document&, std::span<const std::string> collapsed);

// Return the group's descendant visual layer IDs in top-to-bottom order. Empty
// and unknown groups produce an empty vector. Inputs remain borrowed and
// unchanged; the caller owns the result and controls document synchronization.
[[nodiscard]] std::vector<std::string> descendant_layer_ids(
    const iiSharedCanvas::Document&, std::string_view group_id);
} // namespace congregation::native

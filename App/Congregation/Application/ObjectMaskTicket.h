#pragma once

#include "SemanticSelectionTicket.h"
#include <string>

namespace congregation::native {

// A detached owner-thread token adds the exact source layer to the existing
// document, history, frame and selection identities. It retains no owner.
struct ObjectMaskTicket final {
    SemanticSelectionTicket selection;
    std::string layer_id;
    // Optional edit-target identities distinguish a selected group mask from
    // its projected child and from the same layer's image pixels. Ordinary
    // inference tickets leave these defaults unchanged.
    std::string layer_node_id;
    bool layer_mask = false, group_mask = false;
};

// Publication is allowed only for the same live session and source layer,
// with no conflicting interaction. The serialized document owner supplies
// both observations and remains responsible for the actual history edit.
[[nodiscard]] inline bool object_mask_ticket_is_current(const ObjectMaskTicket& request,
    const ObjectMaskTicket& current,bool interacting) noexcept {
    return !request.layer_id.empty() && request.layer_id==current.layer_id &&
        request.layer_node_id==current.layer_node_id && request.layer_mask==current.layer_mask &&
        request.group_mask==current.group_mask &&
        semantic_selection_ticket_is_current(request.selection,current.selection,interacting);
}
} // namespace congregation::native

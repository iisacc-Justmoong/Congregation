#pragma once

#include "SemanticSelectionTicket.h"
#include <string>

namespace congregation::native {

// A detached owner-thread token adds the exact source layer to the existing
// document, history, frame and selection identities. It retains no owner.
struct ObjectMaskTicket final {
    SemanticSelectionTicket selection;
    std::string layer_id;
};

// Publication is allowed only for the same live session and source layer,
// with no conflicting interaction. The serialized document owner supplies
// both observations and remains responsible for the actual history edit.
[[nodiscard]] inline bool object_mask_ticket_is_current(const ObjectMaskTicket& request,
    const ObjectMaskTicket& current,bool interacting) noexcept {
    return !request.layer_id.empty() && request.layer_id==current.layer_id &&
        semantic_selection_ticket_is_current(request.selection,current.selection,interacting);
}
} // namespace congregation::native

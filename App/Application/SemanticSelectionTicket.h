#pragma once

#include <Canvas/SelectionEdgesPolicy.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <string>

namespace congregation::native {

// The owner records detached identities before starting inference. Shared
// immutable selection values keep identities alive without retaining a
// mutable document, window, inference worker or authority to edit them.
struct SemanticSelectionTicket final {
    std::string document_id;
    std::uint64_t revision = 0, history_generation = 0;
    int frame = -1;
    PixelSelectionIdentity selection;
    iiSharedCanvas::CanvasRegion active_canvas;
};

// A result is publishable only while the owner observes the same session,
// content, selection, frame and active canvas, with no conflicting edit in
// progress. This comparison reads values only and is safe on a serialized
// owner thread; the caller remains responsible for applying the result.
[[nodiscard]] inline bool semantic_selection_ticket_is_current(
    const SemanticSelectionTicket& request, const SemanticSelectionTicket& current,
    bool interacting) noexcept
{
    return !interacting && !request.document_id.empty() && request.frame >= 0 &&
        request.document_id == current.document_id && request.revision == current.revision &&
        request.history_generation == current.history_generation && request.frame == current.frame &&
        request.active_canvas == current.active_canvas &&
        request.selection.dense == current.selection.dense && request.selection.tiled == current.selection.tiled;
}

} // namespace congregation::native

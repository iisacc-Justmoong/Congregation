#include "DocumentWindow.h"
#include <exception>
#include <string>
#include <utility>

namespace congregation::native {
WorkspaceResult execute_document_window(DocumentWorkspaceState& state, const WorkspaceRequest& request,
                                         CanvasView& view, Artwork& fallback, Artwork*& active)
{
    auto blocked = [&](std::string message) {
        auto result = execute_document_workspace(state, {});
        result.error = std::move(message);
        return result;
    };
    if (!active || !view.references_document(*active))
        return blocked("The active canvas owner is inconsistent");
    const auto current = active_workspace_artwork(state);
    const bool adopting_startup = !current && request.operation == WorkspaceOperation::adopt &&
        request.adopted_artwork && request.adopted_artwork->get() == active;
    if ((current && current != active) || (!current && active != &fallback && !adopting_startup))
        return blocked("The window and document workspace are inconsistent");

    // A cancellation never changes ownership and remains available during an
    // input gesture. Every other transition which can change active owners is
    // rejected before the session or any closed-owner lifetime is changed.
    const bool cancellation = (request.operation == WorkspaceOperation::decide && request.decision == ii::document::Decision::cancel)
        || (request.operation == WorkspaceOperation::complete && request.outcome != ii::document::Outcome::success);
    const bool changes_owner = request.operation != WorkspaceOperation::snapshot &&
        request.operation != WorkspaceOperation::synchronize && request.operation != WorkspaceOperation::mark_saved &&
        request.operation != WorkspaceOperation::restore_recent &&
        !(request.operation == WorkspaceOperation::save && request.token == 0);
    if (changes_owner && !cancellation) {
        if (view.interaction_active() || view.polygon_active() || view.crop_active() || view.quick_mask_active() ||
            fallback.stroke_active())
            return blocked("Finish the current canvas interaction before changing documents");
        for (const auto& document : state.documents)
            if (!document.artwork || document.artwork->stroke_active())
                return blocked("Finish the current stroke before changing documents");
    }

    auto result = execute_document_workspace(state, request);
    auto* next = active_workspace_artwork(state);
    if (!next) next = &fallback;
    if (next == active) return result;
    try {
        if (!view.switch_document(*next)) {
            result.error = "The canvas could not switch documents";
            return result;
        }
        active = next;
    } catch (const std::exception& error) {
        // switch_document may have rebound before a presentation error. Tell
        // the caller the actual owner, and return the closed owners so that
        // an old binding cannot outlive its storage during error recovery.
        if (view.references_document(*next)) active = next;
        result.error = error.what();
    }
    return result;
}
} // namespace congregation::native

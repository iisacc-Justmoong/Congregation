#pragma once

#include "DocumentWorkspace.h"

namespace congregation::native {
// Window-owned, UI-thread-serialized state. The guard owns no documents,
// callbacks or platform resources; the host performs every returned action.
struct DocumentCloseGuard {
    bool pending = false;
};

enum class DocumentCloseEvent { request, progress };
enum class DocumentCloseAction { start, wait, allow, cancel };

// Request starts one close-all sequence, or waits for the existing one.
// Progress may allow the window to close only after the session explicitly
// completed and reported no open documents. Cancellation, I/O failure,
// stale effects and inconsistent results all leave the window open. The
// caller supplies the detached result and retains any closed owners until
// views have rebound; no external state is accessed by this function.
[[nodiscard]] inline DocumentCloseAction execute_document_close_guard(
    DocumentCloseGuard& guard, DocumentCloseEvent event, const WorkspaceResult& result)
{
    if (event == DocumentCloseEvent::request) {
        if (guard.pending) return DocumentCloseAction::wait;
        guard.pending = true;
        return DocumentCloseAction::start;
    }
    if (!guard.pending) return DocumentCloseAction::cancel;
    if (result.error.empty() && result.session.status == ii::document::Status::pending &&
        (result.session.effect.kind == ii::document::EffectKind::decide_close ||
         result.session.effect.kind == ii::document::EffectKind::save))
        return DocumentCloseAction::wait;
    guard.pending = false;
    if (result.error.empty() && result.session.status == ii::document::Status::completed &&
        result.session.effect.kind == ii::document::EffectKind::none && result.session.documents.empty())
        return DocumentCloseAction::allow;
    return DocumentCloseAction::cancel;
}
} // namespace congregation::native

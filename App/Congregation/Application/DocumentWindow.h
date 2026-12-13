#pragma once

#include "DocumentWorkspace.h"
#include <Canvas/CanvasView.h>

namespace congregation::native {
// Perform one host-owned workspace transition and transfer the view binding
// to its new active owner, or to the caller's inert fallback when none remain.
// The host serializes input and retains the returned closed owners until all
// old view references are detached. In-flight crop, mask and pointer input
// block transitions before the session changes. This function does no UI I/O.
[[nodiscard]] WorkspaceResult execute_document_window(DocumentWorkspaceState&, const WorkspaceRequest&,
                                                       CanvasView&, Artwork& fallback, Artwork*& active);
} // namespace congregation::native

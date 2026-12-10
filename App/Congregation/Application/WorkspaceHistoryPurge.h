#pragma once

#include "DocumentWorkspace.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace congregation::native {
// Each value identifies one caller-owned document and its history generation;
// no pointer, callback or file handle is retained by the confirmation.
struct WorkspaceHistoryPurgeEntry {
    std::string id;
    std::filesystem::path recovery;
    std::uint64_t generation = 0;
    friend bool operator==(const WorkspaceHistoryPurgeEntry&, const WorkspaceHistoryPurgeEntry&) = default;
};
struct WorkspaceHistoryPurgeTicket {
    std::vector<WorkspaceHistoryPurgeEntry> documents;
    bool any_history = false;
};

// Capture only after validating every owner and the absence of pending
// document decisions or active strokes. The caller serializes access on the
// owning thread and controls the lifetime of the returned detached value.
[[nodiscard]] std::expected<WorkspaceHistoryPurgeTicket, std::string>
prepare_workspace_history_purge(DocumentWorkspaceState&);

// Revalidate the complete ticket before releasing any history. No document,
// selection, source file or session ownership is changed. On stale identity,
// changed history, an active stroke or a pending close, nothing is purged.
[[nodiscard]] std::expected<void, std::string>
execute_workspace_history_purge(DocumentWorkspaceState&, const WorkspaceHistoryPurgeTicket&);
} // namespace congregation::native

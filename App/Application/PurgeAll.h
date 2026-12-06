#pragma once

#include "ClipboardImageCache.h"
#include "WorkspaceHistoryPurge.h"
#include <expected>
#include <optional>
#include <string>

namespace congregation::native {
// Detached confirmation data. The caller owns and serializes both sources;
// this value retains neither a document pointer nor operating-system access.
struct PurgeAllTicket final {
    WorkspaceHistoryPurgeTicket history;
    std::optional<ClipboardImageFingerprint> clipboard;
};

// Capture caller-owned document and clipboard identities only after all
// pending decisions and interactions have finished. Failure has no effects.
[[nodiscard]] std::expected<PurgeAllTicket, std::string> prepare_purge_all(
    DocumentWorkspaceState&, const std::optional<ClipboardImageFingerprint>&,
    bool interaction_active, bool decision_pending);

// Recheck the entire captured value on the owner thread before any release.
// A changed document, clipboard, active input or decision rejects the request.
[[nodiscard]] std::expected<void, std::string> validate_purge_all(
    DocumentWorkspaceState&, const PurgeAllTicket&,
    const std::optional<ClipboardImageFingerprint>&, bool interaction_active, bool decision_pending);
} // namespace congregation::native

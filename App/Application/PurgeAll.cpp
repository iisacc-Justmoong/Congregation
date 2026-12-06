#include "PurgeAll.h"
#include <exception>
#include <utility>

namespace congregation::native {
std::expected<PurgeAllTicket, std::string> prepare_purge_all(
    DocumentWorkspaceState& workspace, const std::optional<ClipboardImageFingerprint>& clipboard,
    bool interaction_active, bool decision_pending) {
    if (interaction_active || decision_pending)
        return std::unexpected("Finish the current interaction or document decision first");
    auto history = prepare_workspace_history_purge(workspace);
    if (!history) return std::unexpected(history.error());
    try { return PurgeAllTicket{std::move(*history), clipboard}; }
    catch (const std::exception& error) { return std::unexpected(error.what()); }
}
std::expected<void, std::string> validate_purge_all(
    DocumentWorkspaceState& workspace, const PurgeAllTicket& ticket,
    const std::optional<ClipboardImageFingerprint>& clipboard, bool interaction_active, bool decision_pending) {
    if (interaction_active || decision_pending)
        return std::unexpected("Finish the current interaction or document decision first");
    const auto history = prepare_workspace_history_purge(workspace);
    if (!history) return std::unexpected(history.error());
    if (history->documents != ticket.history.documents || history->any_history != ticket.history.any_history ||
        clipboard != ticket.clipboard)
        return std::unexpected("The open documents, histories or copied image changed; request the purge again");
    return {};
}
} // namespace congregation::native

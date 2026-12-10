#include "WorkspaceHistoryPurge.h"
#include <algorithm>
#include <exception>
#include <set>
#include <utility>

namespace congregation::native {
std::expected<WorkspaceHistoryPurgeTicket, std::string>
prepare_workspace_history_purge(DocumentWorkspaceState& state) {
    try {
        const auto snapshot = state.session.execute({});
        if (snapshot.effect.kind != ii::document::EffectKind::none || !snapshot.closed.empty())
            return std::unexpected("Complete the current document decision first");
        if (snapshot.documents.size() != state.documents.size())
            return std::unexpected("Document ownership and session are inconsistent");
        WorkspaceHistoryPurgeTicket ticket;
        ticket.documents.reserve(state.documents.size());
        std::set<std::string> identities;
        for (const auto& owner : state.documents) {
            if (owner.id.empty() || !identities.insert(owner.id).second || !owner.artwork ||
                !owner.artwork->history_purge_ready() || owner.artwork->recovery().empty() ||
                std::ranges::find(snapshot.documents, owner.id, &ii::document::Document::id) == snapshot.documents.end())
                return std::unexpected("A document is unavailable or has an active stroke");
            ticket.documents.push_back({owner.id, owner.artwork->recovery(), owner.artwork->history_generation()});
            ticket.any_history |= owner.artwork->can_undo() || owner.artwork->can_redo();
        }
        return ticket;
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
std::expected<void, std::string>
execute_workspace_history_purge(DocumentWorkspaceState& state, const WorkspaceHistoryPurgeTicket& ticket) {
    const auto current = prepare_workspace_history_purge(state);
    if (!current) return std::unexpected(current.error());
    if (current->documents != ticket.documents || current->any_history != ticket.any_history)
        return std::unexpected("The open documents or their histories changed; request the purge again");
    // The owner thread prevents further changes between the complete preflight
    // and these no-I/O releases. All known failure conditions were checked for
    // every document before the first history branch is removed.
    for (auto& owner : state.documents)
        if (!owner.artwork->purge_histories())
            return std::unexpected("A preflighted document could not release its history");
    return {};
}
} // namespace congregation::native

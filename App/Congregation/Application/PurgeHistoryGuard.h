#pragma once

#include <cstdint>
#include <filesystem>

namespace congregation::native {
// A confirmation owns a snapshot of the document identity and session token;
// it owns neither the document nor its history and carries no system access.
struct HistoryPurgeTicket final {
    std::filesystem::path document;
    std::uint64_t generation = 0;
};

// The application supplies all current state on its owner thread. An absent or
// changed document, any published history/selection change, or an active edit
// invalidates the request. This pure check has no effects or borrowed lifetime.
[[nodiscard]] inline bool history_purge_request_is_current(
    const HistoryPurgeTicket& ticket, const std::filesystem::path& document,
    std::uint64_t generation, bool interaction_active) noexcept
{
    return !interaction_active && !ticket.document.empty() && ticket.document == document &&
           ticket.generation == generation;
}
} // namespace congregation::native

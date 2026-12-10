#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {

// A value-only snapshot captured before a folder picker is opened. The host
// owns all referenced document state and serializes comparison and export.
struct QuickExportTicket {
    std::filesystem::path document;
    std::uint64_t revision = 0;
    std::vector<std::string> selection;
    std::string group;
    std::uint32_t frame = 0;
};

// Reject delayed responses after any source, selection, frame or interaction
// change. This pure comparison accesses no document, picker or filesystem.
[[nodiscard]] inline bool quick_export_request_is_current(
    const QuickExportTicket& ticket, const std::filesystem::path& document, std::uint64_t revision,
    std::span<const std::string> selection, std::string_view group, std::uint32_t frame, bool interacting)
{
    return !interacting && ticket.document == document && ticket.revision == revision &&
           std::equal(ticket.selection.begin(), ticket.selection.end(), selection.begin(), selection.end()) &&
           ticket.group == group && ticket.frame == frame;
}

} // namespace congregation::native

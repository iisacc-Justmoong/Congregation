#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <span>
#include <string_view>
#include <vector>

namespace congregation::native {
// A borrowed row identity; its owner keeps the string alive for this call.
struct LayerFilterRow final {
    std::string_view id;
    bool audio = false;
};

// Return source indexes in their original order without changing row data.
// Only the owner thread may change the borrowed inputs during the call. An
// empty or non-layer selection has no visible rows in isolated mode.
[[nodiscard]] inline std::vector<std::size_t> visible_layer_rows(
    std::span<const LayerFilterRow> rows, bool isolated, std::string_view selected)
{
    std::vector<std::size_t> result;
    result.reserve(isolated ? 1 : rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (!isolated || (!selected.empty() && !rows[i].audio && rows[i].id == selected))
            result.push_back(i);
    return result;
}
// The multi-selection projection preserves source row order and never admits
// audio. IDs and rows are borrowed only while this pure function executes.
[[nodiscard]] inline std::vector<std::size_t> visible_layer_rows(
    std::span<const LayerFilterRow> rows, bool isolated, std::span<const std::string> selected)
{
    std::vector<std::size_t> result;
    result.reserve(isolated ? selected.size() : rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (!isolated || (!rows[i].audio && std::ranges::find(selected, rows[i].id) != selected.end()))
            result.push_back(i);
    return result;
}
} // namespace congregation::native

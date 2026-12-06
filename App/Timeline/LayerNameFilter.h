#pragma once

#include <iiTextServices>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// Borrowed identities and names remain owned by the caller for this request.
struct LayerNameRow final {
    std::string_view id;
    std::string_view name;
    bool audio = false;
};

// Project matching layer indexes without mutating rows. Explicit root-locale
// search keeps results independent of the process locale; malformed UTF-8 or
// a Unicode backend error returns no partial projection. Thread safety follows
// iiTextServices and the caller must keep borrowed rows immutable for the call.
[[nodiscard]] inline std::expected<std::vector<std::size_t>, std::string> matching_layer_rows(
    std::span<const LayerNameRow> rows, std::string_view query)
{
    std::vector<std::size_t> result;
    result.reserve(rows.size());
    ii::text::SearchRequest request;
    request.query = query;
    request.options.locale = "und";
    request.options.case_sensitive = false;
    request.options.diacritic_sensitive = true;
    request.options.limit = 1;
    // Validate a nonempty query even when there are no matching source rows.
    if (!query.empty()) {
        const auto validation = ii::text::search(request);
        if (validation.error != ii::text::Error::none) return std::unexpected(validation.message);
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].audio) continue;
        if (query.empty()) { result.push_back(i); continue; }
        request.text = rows[i].name;
        const auto match = ii::text::search(request);
        if (match.error != ii::text::Error::none) return std::unexpected(match.message);
        if (!match.matches.empty()) result.push_back(i);
    }
    return result;
}
} // namespace congregation::native

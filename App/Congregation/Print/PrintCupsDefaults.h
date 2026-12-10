#pragma once
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// Detached defaults from one already selected destination. An absent value
// means the destination did not declare that default; it is not an invented
// setting. The caller separately considers user options, which take precedence.
struct CupsJobDefaults final {
    std::optional<int> orientation_requested;
    std::optional<int> number_up;
    std::optional<std::string> sides;
    std::optional<std::string> print_scaling;
    std::vector<std::string> job_sheets;
};
// All handles are borrowed and belong to the caller. Permission to read the
// explicitly selected destination's cached capabilities is independently
// supplied. No printer is discovered and no job or document is created.
struct CupsJobDefaultsRequest final {
    void* connection;
    void* destination;
    void* information;
    bool allow_read;
};
// Reject malformed, unknown or excessive attributes without partial output.
// The owner serializes access and keeps the handles alive for this call.
[[nodiscard]] std::expected<CupsJobDefaults,std::string_view>
read_cups_job_defaults(const CupsJobDefaultsRequest&);
} // namespace congregation::native

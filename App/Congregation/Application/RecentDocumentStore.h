#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
enum class RecentStoreOperation { read, write };

// Caller-owned observation. An absent original means no file existed; a
// present original is the exact last-read data used for optimistic updates.
struct RecentStoreSnapshot {
    std::vector<std::string> paths;
    std::optional<std::string> original;
};

// The host explicitly supplies the store path and, for a write, both its last
// observation and desired ordered paths. The call does not inspect or open
// the recent documents themselves. A caller serializes its own requests.
struct RecentStoreRequest {
    RecentStoreOperation operation = RecentStoreOperation::read;
    std::filesystem::path store;
    std::vector<std::string> paths;
    std::optional<std::string> original;
};

// Read or atomically publish one bounded UTF-8 list. Invalid data, symlinks,
// inaccessible storage and concurrent changes return an owned error without
// replacing the existing file or changing the caller's input values.
[[nodiscard]] std::expected<RecentStoreSnapshot, std::string> execute_recent_store(const RecentStoreRequest&);
} // namespace congregation::native

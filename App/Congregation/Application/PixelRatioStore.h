#pragma once

#include "PixelRatioCatalog.h"
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
enum class PixelRatioStoreOperation { read, write };

// The host supplies the absolute settings path, defaults and last observed
// bytes. A missing original requests exclusive creation, never replacement.
struct PixelRatioStoreRequest {
    PixelRatioStoreOperation operation = PixelRatioStoreOperation::read;
    std::filesystem::path store;
    std::vector<PixelRatioEntry> defaults;
    std::vector<PixelRatioEntry> entries;
    std::optional<std::string> original;
};

// Results own their catalog and observed bytes; no file handle or mutable
// reference survives the call. The caller serializes access and publication.
struct PixelRatioStoreSnapshot {
    std::vector<PixelRatioEntry> entries;
    std::optional<std::string> original;
};

// Reads without creating a missing file, or performs an exclusive/checked
// write. Corruption, unsupported versions, links and conflicts return an
// error while preserving the file and all caller-owned values.
[[nodiscard]] std::expected<PixelRatioStoreSnapshot, std::string>
execute_pixel_ratio_store(const PixelRatioStoreRequest&);
} // namespace congregation::native

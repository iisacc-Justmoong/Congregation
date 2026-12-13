#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// The lossless catalog encodes eight hexadecimal characters per pixel. The
// host can use this ceiling before copying caller-supplied tiles; JSON metadata
// must also fit within the same bounded file.
inline constexpr std::size_t pattern_catalog_maximum_bytes = 64U * 1024U * 1024U;
inline constexpr std::size_t pattern_catalog_maximum_pixels = pattern_catalog_maximum_bytes / 8;

// The catalog owns metadata and a detached color tile. It does not retain the
// source document, a window or an open file handle.
struct StoredPatternPreset final {
    std::string id;
    std::string name;
    ::RasterLayer tile;
};
enum class PatternPresetStoreOperation { read, write };

// The host supplies an absolute path and serializes accesses to it. A checked
// write carries the exact previously observed file bytes; no path is derived
// from untrusted names or identities.
struct PatternPresetStoreRequest final {
    PatternPresetStoreOperation operation = PatternPresetStoreOperation::read;
    std::filesystem::path store;
    std::vector<StoredPatternPreset> entries;
    std::optional<std::string> original;
};
struct PatternPresetStoreSnapshot final {
    std::vector<StoredPatternPreset> entries;
    std::optional<std::string> original;
};

// Validate and serialize a detached catalog without file access. Ownership and
// synchronization remain with the caller; limits match the checked write.
[[nodiscard]] std::expected<std::string, std::string>
encode_pattern_preset_catalog(const std::vector<StoredPatternPreset>& entries);

// Read or atomically publish one bounded, versioned catalog. Invalid data,
// duplicate metadata, links, inaccessible files and stale contents fail before
// replacing an existing catalog. A missing read creates no file. The caller
// owns synchronization, paths, input lifetimes and every returned value.
[[nodiscard]] std::expected<PatternPresetStoreSnapshot, std::string>
execute_pattern_preset_store(const PatternPresetStoreRequest& request);

} // namespace congregation::native

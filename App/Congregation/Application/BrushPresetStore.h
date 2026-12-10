#pragma once

#include <Brush/BrushPreset.h>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// The application owns both a stable metadata identity and the detached paint
// engine preset. No reference to a document, window or open file is retained.
struct StoredBrushPreset final {
    std::string id;
    BrushPreset preset;
};
enum class BrushPresetStoreOperation { read, write };

// The caller supplies an absolute catalog path and, for a checked write, the
// exact bytes previously observed. No path is derived from a preset's name.
struct BrushPresetStoreRequest final {
    BrushPresetStoreOperation operation = BrushPresetStoreOperation::read;
    std::filesystem::path store;
    std::vector<StoredBrushPreset> entries;
    std::optional<std::string> original;
};

// This result owns all decoded data and the optimistic-concurrency token. A
// missing file produces an empty catalog without creating a file.
struct BrushPresetStoreSnapshot final {
    std::vector<StoredBrushPreset> entries;
    std::optional<std::string> original;
};

// Validate and serialize a detached catalog without accessing any file. The
// caller owns the input and output and may use this preflight before a
// multi-catalog operation; the same limits apply to a subsequent checked write.
[[nodiscard]] std::expected<std::string, std::string>
encode_brush_preset_catalog(const std::vector<StoredBrushPreset>& entries);

// Read or atomically publish one bounded catalog. Invalid presets, corrupt
// data, links, inaccessible paths and concurrent changes fail without changing
// caller data or replacing an existing catalog. Calls accessing the same path
// must be orchestrated externally; no file handle survives this synchronous call.
[[nodiscard]] std::expected<BrushPresetStoreSnapshot, std::string>
execute_brush_preset_store(const BrushPresetStoreRequest& request);
} // namespace congregation::native

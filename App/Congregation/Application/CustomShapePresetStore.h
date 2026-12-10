#pragma once

#include "Canvas/CustomShapeCapture.h"
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// Shared limits bound catalog decoding and proposals before geometry is copied.
struct CustomShapePresetLimits final {
    static constexpr std::size_t catalog_bytes = 64U * 1024U * 1024U;
    static constexpr std::size_t payload_bytes = 4U * 1024U * 1024U;
    static constexpr std::size_t entries = 128;
    static constexpr std::size_t paths = CustomShapeGeometryLimits::paths;
    static constexpr std::size_t commands = CustomShapeGeometryLimits::commands;
};

// Each entry owns a detached vector snapshot and its catalog metadata. No
// object in the result borrows the originating document or an open file.
struct StoredCustomShapePreset final {
    std::string id, name;
    CapturedCustomShape shape;
};
enum class CustomShapePresetStoreOperation { read, write };

// The caller owns synchronization and supplies an absolute catalog path. A
// checked write carries the exact bytes observed by the preceding read.
struct CustomShapePresetStoreRequest final {
    CustomShapePresetStoreOperation operation = CustomShapePresetStoreOperation::read;
    std::filesystem::path store;
    std::vector<StoredCustomShapePreset> entries;
    std::optional<std::string> original;
};
struct CustomShapePresetStoreSnapshot final {
    std::vector<StoredCustomShapePreset> entries;
    std::optional<std::string> original;
};

// Validate and serialize detached shape presets without accessing storage.
// The caller owns synchronization and both the input and resulting bytes.
[[nodiscard]] std::expected<std::string, std::string>
encode_custom_shape_preset_catalog(const std::vector<StoredCustomShapePreset>& entries);

// Read or atomically publish a bounded versioned catalog. Bad geometry,
// collisions, links, corruption, a stale snapshot and IO errors preserve the
// prior file. Calls require external serialization for each catalog path.
[[nodiscard]] std::expected<CustomShapePresetStoreSnapshot, std::string>
execute_custom_shape_preset_store(const CustomShapePresetStoreRequest& request);

} // namespace congregation::native

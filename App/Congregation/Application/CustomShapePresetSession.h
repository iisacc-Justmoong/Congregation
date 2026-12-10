#pragma once

#include "CustomShapePresetStore.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// The owning host serializes this catalog snapshot and explicitly supplies the
// path. It retains no document, window, open file or external execution object.
struct CustomShapePresetSessionState final {
    std::filesystem::path store;
    std::vector<StoredCustomShapePreset> entries;
    std::optional<std::string> original;
    std::uint64_t generation = 0;
    bool loaded = false;
};
enum class CustomShapePresetSessionOperation { load, define };
struct CustomShapePresetSessionRequest final {
    CustomShapePresetSessionOperation operation = CustomShapePresetSessionOperation::load;
    std::uint64_t expected_generation = 0;
    StoredCustomShapePreset entry;
};
struct CustomShapePresetSessionResult final {
    std::uint64_t generation = 0;
    std::string id;
};

// A stale generation, duplicate, invalid payload or failed checked file commit
// leaves both state and the prior catalog unchanged. The caller owns state,
// request and result and controls the execution order of independent sessions.
[[nodiscard]] std::expected<CustomShapePresetSessionResult, std::string>
execute_custom_shape_preset_session(CustomShapePresetSessionState& state,
                                    const CustomShapePresetSessionRequest& request);
} // namespace congregation::native

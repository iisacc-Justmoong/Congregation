#pragma once

#include "BrushPresetStore.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// A single host owns this snapshot and serializes requests. The catalog path
// and all identities are injected; no document, window or file handle is owned.
struct BrushPresetSessionState final {
    std::filesystem::path store;
    std::vector<StoredBrushPreset> entries;
    std::optional<std::string> original;
    std::uint64_t generation = 0;
    bool loaded = false;
};
enum class BrushPresetSessionOperation { load, define };

// A definition carries the generation observed when naming began, a stable
// caller-supplied identity and an owned detached sampled preset.
struct BrushPresetSessionRequest final {
    BrushPresetSessionOperation operation = BrushPresetSessionOperation::load;
    std::uint64_t expected_generation = 0;
    StoredBrushPreset entry;
};
struct BrushPresetSessionResult final {
    std::uint64_t generation = 0;
    std::string id;
};

// Load a snapshot or commit a new preset with checked storage. Stale requests,
// duplicate identities/names and I/O errors leave the state and file intact.
// The caller retains serialization and owns all returned state and lifetimes.
[[nodiscard]] std::expected<BrushPresetSessionResult, std::string>
execute_brush_preset_session(BrushPresetSessionState& state, const BrushPresetSessionRequest& request);
} // namespace congregation::native

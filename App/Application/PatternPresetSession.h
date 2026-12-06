#pragma once

#include "PatternPresetStore.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// A host owns this snapshot and serializes its operations. Storage location,
// identities and tile data are supplied explicitly; no document or window is
// retained and no file handle outlives one synchronous operation.
struct PatternPresetSessionState final {
    std::filesystem::path store;
    std::vector<StoredPatternPreset> entries;
    std::optional<std::string> original;
    std::uint64_t generation = 0;
    bool loaded = false;
};
enum class PatternPresetSessionOperation { load, define };
struct PatternPresetSessionRequest final {
    PatternPresetSessionOperation operation = PatternPresetSessionOperation::load;
    std::uint64_t expected_generation = 0;
    StoredPatternPreset entry;
};
struct PatternPresetSessionResult final {
    std::uint64_t generation = 0;
    std::string id;
};

// Load the caller's catalog or commit one detached tile after checking both
// the observed generation and the file bytes. A stale request, duplicate or
// storage failure leaves the session and existing file unchanged. The caller
// controls synchronization and owns the state and returned result.
[[nodiscard]] std::expected<PatternPresetSessionResult, std::string>
execute_pattern_preset_session(PatternPresetSessionState& state, const PatternPresetSessionRequest& request);
} // namespace congregation::native

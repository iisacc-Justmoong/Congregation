#pragma once

#include "PixelRatioStore.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// One host owns this state and explicitly serializes requests. The settings
// path and default values are injected; no document or native window is owned.
struct PixelRatioSessionState {
    std::filesystem::path store;
    std::vector<PixelRatioEntry> defaults;
    std::vector<PixelRatioEntry> entries;
    std::optional<std::string> original;
    std::uint64_t generation = 0;
    bool loaded = false;
};
enum class PixelRatioSessionOperation { load, define, erase, reset_append, reset_replace };
// Mutations require the generation observed when a choice or dialog opened.
// A cancelled interaction is represented by making no request.
struct PixelRatioSessionRequest {
    PixelRatioSessionOperation operation = PixelRatioSessionOperation::load;
    std::uint64_t expected_generation = 0;
    std::string id, name, factor;
};
struct PixelRatioSessionResult {
    std::vector<PixelRatioEntry> entries;
    std::uint64_t generation = 0;
};
// A checked write precedes publishing new state. Stale requests, invalid
// values and I/O conflicts leave the owned state and existing file untouched.
// Calls are synchronous; no callback, file handle or cross-thread access is
// retained. File access is limited to the explicit path in the supplied state.
[[nodiscard]] std::expected<PixelRatioSessionResult, std::string>
execute_pixel_ratio_session(PixelRatioSessionState&, const PixelRatioSessionRequest&);
} // namespace congregation::native

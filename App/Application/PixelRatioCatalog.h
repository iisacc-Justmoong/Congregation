#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace congregation::native {

// A preset is a caller-owned value. IDs and names remain stable until an
// explicit deletion; components are positive unsigned 32-bit integers.
struct PixelRatioEntry {
    std::string id;
    std::string name;
    std::uint32_t numerator = 0;
    std::uint32_t denominator = 0;
    bool builtin = false;
    friend bool operator==(const PixelRatioEntry&, const PixelRatioEntry&) = default;
};

enum class PixelRatioOperation { define, erase, reset_append, reset_replace };

// The host supplies identities, text and all defaults explicitly. There is no
// filesystem, global state or document authority at this boundary.
struct PixelRatioRequest {
    PixelRatioOperation operation = PixelRatioOperation::define;
    std::string id;
    std::string name;
    std::string factor;
};

// Returns an independent value copy of the documented default presets; the
// immutable definitions are shared with the existing application menu.
[[nodiscard]] std::vector<PixelRatioEntry> default_pixel_ratio_catalog();

// Proposes a complete replacement catalog; errors never modify either input.
// Calls are synchronous and thread-safe when their input values are not being
// concurrently mutated. The caller owns publication and persistence.
[[nodiscard]] std::expected<std::vector<PixelRatioEntry>, std::string>
execute_pixel_ratio_catalog(const std::vector<PixelRatioEntry>& current,
                            const std::vector<PixelRatioEntry>& defaults,
                            const PixelRatioRequest& request);
} // namespace congregation::native

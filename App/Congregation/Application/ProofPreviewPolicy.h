#pragma once
#include <iiColorManager/ColorManagement.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// Detached policy data. Profile basenames are resolved only against the
// resource directory supplied by the window owner; this value owns no files.
struct ProofPreviewPolicy final {
    std::string source_profile,display_profile,proof_profile,proof_label;
    std::uint32_t warning_argb;
    double warning_opacity;
    std::size_t maximum_tile_pixels,maximum_profile_bytes;
    iiColorManager::RenderingIntent display_intent,proof_intent;
    bool black_point_compensation;
    // Published Machado 2009 severity-1 matrices; both act in linear sRGB.
    std::array<double,9> protanopia_matrix,deuteranopia_matrix;
    // Optional for old policies; zero means the legacy RGB mode is unavailable.
    double legacy_mac_gamma=0;
};

// Parse only the provided bytes and return an owned policy, without accessing
// the filesystem. The input is borrowed synchronously; all failure paths are
// explicit and carry no partial policy. Concurrent calls share no state.
[[nodiscard]] std::expected<ProofPreviewPolicy,std::string_view>
parse_proof_preview_policy(std::string_view bytes);
} // namespace congregation::native

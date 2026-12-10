#pragma once

#include "ProofMode.h"
#include <iiColorManager/ColorManagement.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {

// Window-owned presentation settings. ICC bytes are detached from their
// resource files, and the window controls their lifetime and synchronization.
// The input composite is encoded sRGB; the display profile must describe the
// encoded output expected by the canvas renderer.
struct ProofPreviewSettings final {
    iiColorManager::ProfileData source_profile,display_profile,proof_profile;
    bool proof_colors,gamut_warning;
    std::uint32_t warning_argb;
    double warning_opacity;
    std::size_t maximum_pixels,maximum_profile_bytes;
    iiColorManager::RenderingIntent display_intent,proof_intent;
    bool black_point_compensation;
    ProofMode mode=ProofMode::working_cmyk;
    std::array<double,9> vision_matrix{};
    // Zero disables the legacy RGB simulation for older policy resources.
    double legacy_mac_gamma=0;
    // The current display profile is supplied by the window owner. No system
    // display is searched by this value or the tile operation.
    std::optional<iiColorManager::ProfileData> monitor_profile;
};

// Explicit, borrowed input and ICC profiles remain alive for the synchronous
// call. Pixel words are straight-alpha ARGB32. The caller owns profile choice,
// warning color, opacity and resource budgets; no monitor is inferred.
struct ProofPreviewRequest final {
    std::uint32_t width,height;
    std::span<const std::uint32_t> pixels;
    const iiColorManager::ProfileData& source_profile;
    const iiColorManager::ProfileData& display_profile;
    const iiColorManager::ProfileData& proof_profile;
    bool proof_colors,gamut_warning;
    std::uint32_t warning_argb;
    double warning_opacity;
    std::size_t maximum_pixels,maximum_profile_bytes;
    iiColorManager::RenderingIntent display_intent,proof_intent;
    bool black_point_compensation;
    ProofMode mode=ProofMode::working_cmyk;
    std::array<double,9> vision_matrix{};
    double legacy_mac_gamma=0;
    // Borrowed for this synchronous call. Required only for Monitor RGB.
    const iiColorManager::ProfileData* monitor_profile=nullptr;
};

// Stateless tile operation. It returns detached display pixels and never edits
// the document, changes global CMS alarms, discovers profiles or retains data.
// Concurrent calls are independent; invalid profiles and budgets fail without
// a partial result. Overlays and other UI content remain the caller's concern.
class ProofPreview final {
public:
    [[nodiscard]] std::expected<std::vector<std::uint32_t>,std::string>
    execute(const ProofPreviewRequest&) const;
};
} // namespace congregation::native

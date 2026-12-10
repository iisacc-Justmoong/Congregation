#pragma once
#include <optional>
#include <string_view>
namespace congregation::native {
// Window-local presentation choice. These values do not change the document's
// color data, profiles, ownership, or serialized representation.
enum class ProofMode { working_cmyk,protanopia,deuteranopia,cyan_plate,magenta_plate,yellow_plate,
                       black_plate,cmy_plates,legacy_mac_rgb,internet_srgb,monitor_rgb };

// Photoshop's three unmanaged-RGB simulations cannot represent Lab or
// CMYK document numbers. The document owner supplies that separate condition.
[[nodiscard]] constexpr bool proof_mode_requires_rgb_numbers(ProofMode value) noexcept {
    return value==ProofMode::legacy_mac_rgb || value==ProofMode::internet_srgb || value==ProofMode::monitor_rgb;
}

// Stable agent names are independent of translated menu labels. Unknown names
// carry no authority and are rejected by the owner before rendering.
[[nodiscard]] constexpr std::optional<ProofMode> proof_mode_from_name(std::string_view value) noexcept {
    if (value=="working_cmyk") return ProofMode::working_cmyk;
    if (value=="protanopia") return ProofMode::protanopia;
    if (value=="deuteranopia") return ProofMode::deuteranopia;
    if (value=="cyan_plate") return ProofMode::cyan_plate;
    if (value=="magenta_plate") return ProofMode::magenta_plate;
    if (value=="yellow_plate") return ProofMode::yellow_plate;
    if (value=="black_plate") return ProofMode::black_plate;
    if (value=="cmy_plates") return ProofMode::cmy_plates;
    if (value=="legacy_mac_rgb") return ProofMode::legacy_mac_rgb;
    if (value=="internet_srgb") return ProofMode::internet_srgb;
    if (value=="monitor_rgb") return ProofMode::monitor_rgb;
    return {};
}
[[nodiscard]] constexpr std::string_view proof_mode_label(ProofMode value) noexcept {
    switch (value) {
    case ProofMode::working_cmyk:return "Working CMYK";
    case ProofMode::protanopia:return "Protanopia-type";
    case ProofMode::deuteranopia:return "Deuteranopia-type";
    case ProofMode::cyan_plate:return "Working Cyan Plate";
    case ProofMode::magenta_plate:return "Working Magenta Plate";
    case ProofMode::yellow_plate:return "Working Yellow Plate";
    case ProofMode::black_plate:return "Working Black Plate";
    case ProofMode::cmy_plates:return "Working CMY Plates";
    case ProofMode::legacy_mac_rgb:return "Legacy Macintosh RGB (Gamma 1.8)";
    case ProofMode::internet_srgb:return "Internet Standard RGB (sRGB)";
    case ProofMode::monitor_rgb:return "Monitor RGB";
    }
    return {};
}
} // namespace congregation::native

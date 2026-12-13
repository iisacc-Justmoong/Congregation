#pragma once
#include "Artwork.h"
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// A stable private MIME and versioned, bounded value encoding permit another
// application window to use a copied style without sharing document owners.
[[nodiscard]] constexpr std::string_view layer_style_clipboard_mime() noexcept {
    return "application/vnd.iisacc.congregation.layer-style";
}
// Both operations are pure: the caller owns all bytes and clipboard access.
// Invalid or unsupported versions return an error without partial values.
[[nodiscard]] std::expected<std::vector<std::uint8_t>,std::string> encode_layer_style(const CopiedLayerStyle&);
[[nodiscard]] std::expected<CopiedLayerStyle,std::string> decode_layer_style(std::span<const std::uint8_t>);
} // namespace congregation::native

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// A window owns this detached resource policy. The insertion planner receives
// its values explicitly; parsing never accesses a file or live document.
struct SequenceCaptionPolicy final {
    std::uint32_t default_duration_milliseconds=0;
    std::string initial_text;
    std::string font_family;
    std::uint16_t font_size_permyriad=0,side_margin_permyriad=0,bottom_margin_permyriad=0,
        maximum_height_permyriad=0;
};
// Reject malformed, unsupported, overlarge or unrepresentable resources.
// Calls are independent and safe on immutable input from multiple threads.
[[nodiscard]] std::expected<SequenceCaptionPolicy,std::string_view>
parse_sequence_caption_policy(std::string_view bytes);
} // namespace congregation::native

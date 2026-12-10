#pragma once

#include <array>
#include <string_view>
#include <utility>

namespace congregation::native {

// Intrinsic widths of the labelled actions in the Figma inspector examples.
// Unknown labels return zero so a future provider can use its own sizing.
[[nodiscard]] constexpr double inspector_example_action_width(std::string_view label) noexcept {
    constexpr auto widths = std::to_array<std::pair<std::string_view, double>>({
        {"Create channel", 106}, {"Reset character", 110}, {"Post comment", 102},
        {"Create certificate", 120}, {"Insert glyph", 87}, {"Add stop", 70},
        {"Fit canvas", 76}, {"Reset view", 81}, {"Create snapshot", 114}, {"Clear history", 92},
        {"Apply material", 101}, {"Reset paragraph", 114}, {"Create path", 86},
        {"Duplicate path", 102}, {"Delete path", 85}, {"Load selection", 103},
        {"Stroke path", 85}, {"Apply pattern", 97}, {"Insert shape", 90},
        {"Compare versions", 124}, {"Restore version", 109}, {"Create version", 103},
    });
    for (const auto& [text, width] : widths) if (text == label) return width;
    return 0;
}
} // namespace congregation::native

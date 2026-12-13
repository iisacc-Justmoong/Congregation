#pragma once

#include <array>
#include <string_view>
#include <utility>

namespace congregation::native {

// Intrinsic widths of the exact Figma example selectors. A zero result means
// that no designed width is recorded; real providers may choose their own size.
[[nodiscard]] constexpr double inspector_example_choice_width(std::string_view value) noexcept {
    constexpr auto widths = std::to_array<std::pair<std::string_view, double>>({
        {"Inpaint selection",125}, {"Automatic · Agent",133}, {"Inpainting",86}, {"Auto · pending",113},
        {"Visible layers",105}, {"Active selection",122}, {"Canvas pixels",109}, {"Inside mask",98},
        {"Original",73}, {"New layer",86}, {"None · automatic",128}, {"Default preset",111},
        {"1:1",43}, {"4 images",82}, {"None",59}, {"DPM++ 2M",94}, {"Karras",66},
        {"Auto",56}, {"PNG",54}, {"sRGB",60}, {"Standard",82}, {"Idle",49},
        {"New video layer",122}, {"Select a model",115}, {"24 FPS",70}, {"16:9",53},
        {"1 video",69}, {"Sequential",90}, {"MP4 · H.264",101}, {"Medium",75},
        {"Color",59}, {"Pretendard",94}, {"Regular",73}, {"Open",59}, {"Newest",73},
        {"Current document",136}, {"All layers",81}, {"Society",72}, {"All materials",100},
        {"Left",51}, {"Left to right",97}, {"Document patterns",142}, {"Basic",59},
    });
    for (const auto& [text, width] : widths) if (text == value) return width;
    return 0;
}
} // namespace congregation::native

#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace congregation::native {
// The documented broadcast presets are immutable values. The application and
// independent agents project this shared table without owning mutable state.
struct BuiltinPixelRatio {
    std::string_view id, title;
    std::uint32_t numerator, denominator;
};
[[nodiscard]] constexpr auto builtin_pixel_ratios() noexcept { return std::array{
    BuiltinPixelRatio{"view-aspect-square", "Square (1.0)", 1, 1},
    BuiltinPixelRatio{"view-aspect-ntsc", "D1/DV NTSC (0.91)", 10, 11},
    BuiltinPixelRatio{"view-aspect-pal", "D1/DV PAL (1.09)", 768, 702},
    BuiltinPixelRatio{"view-aspect-ntsc-wide", "D1/DV NTSC Widescreen (1.21)", 40, 33},
    BuiltinPixelRatio{"view-aspect-hdv", "HDV 1080/DVCPRO HD 720 (1.33)", 4, 3},
    BuiltinPixelRatio{"view-aspect-pal-wide", "D1/DV PAL Widescreen (1.46)", 1024, 702},
    BuiltinPixelRatio{"view-aspect-anamorphic", "Anamorphic 2:1 (2.0)", 2, 1},
    BuiltinPixelRatio{"view-aspect-dvcpro", "DVCPRO HD 1080 (1.5)", 3, 2},
}; }
} // namespace congregation::native

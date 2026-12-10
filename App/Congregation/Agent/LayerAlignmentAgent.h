#pragma once

#include "Canvas/LayerAlignment.h"
#include <optional>
#include <string_view>

namespace congregation::native {
// Parse an explicit agent request without retaining caller-owned text. Unknown
// operations have no effect and return an empty result.
[[nodiscard]] constexpr std::optional<LayerLayoutCommand>
layer_layout_command_for_name(std::string_view value) noexcept
{
    using C = LayerLayoutCommand;
    if (value == "align_top") return C::align_top;
    if (value == "align_vertical_centers") return C::align_vertical_centers;
    if (value == "align_bottom") return C::align_bottom;
    if (value == "align_left") return C::align_left;
    if (value == "align_horizontal_centers") return C::align_horizontal_centers;
    if (value == "align_right") return C::align_right;
    if (value == "distribute_top") return C::distribute_top;
    if (value == "distribute_vertical_centers") return C::distribute_vertical_centers;
    if (value == "distribute_bottom") return C::distribute_bottom;
    if (value == "distribute_left") return C::distribute_left;
    if (value == "distribute_horizontal_centers") return C::distribute_horizontal_centers;
    if (value == "distribute_right") return C::distribute_right;
    if (value == "distribute_horizontal_gaps") return C::distribute_horizontal_gaps;
    if (value == "distribute_vertical_gaps") return C::distribute_vertical_gaps;
    return std::nullopt;
}
} // namespace congregation::native

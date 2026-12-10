#pragma once

#include "Canvas/LayerAlignment.h"
#include "Workspace/EditorBackend.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace congregation::native {
// One immutable value describes a native/LVUI menu command and its document
// operation. All string views refer to static literals and require no owner.
struct LayerLayoutMenuOption final {
    ui::Action action;
    LayerLayoutCommand command;
    std::string_view id;
    std::string_view title;
    bool distribution;
};

// Return a detached table instead of exposing mutable or ambient global state.
[[nodiscard]] constexpr auto layer_layout_menu_options() noexcept
{
    using A = ui::Action;
    using C = LayerLayoutCommand;
    return std::array{
        LayerLayoutMenuOption{A::layer_align_top, C::align_top, "layer-align-top", "Top Edges", false},
        LayerLayoutMenuOption{A::layer_align_vertical_centers, C::align_vertical_centers, "layer-align-v-center", "Vertical Centers", false},
        LayerLayoutMenuOption{A::layer_align_bottom, C::align_bottom, "layer-align-bottom", "Bottom Edges", false},
        LayerLayoutMenuOption{A::layer_align_left, C::align_left, "layer-align-left", "Left Edges", false},
        LayerLayoutMenuOption{A::layer_align_horizontal_centers, C::align_horizontal_centers, "layer-align-h-center", "Horizontal Centers", false},
        LayerLayoutMenuOption{A::layer_align_right, C::align_right, "layer-align-right", "Right Edges", false},
        LayerLayoutMenuOption{A::layer_distribute_top, C::distribute_top, "layer-distribute-top", "Top Edges", true},
        LayerLayoutMenuOption{A::layer_distribute_vertical_centers, C::distribute_vertical_centers, "layer-distribute-v-center", "Vertical Centers", true},
        LayerLayoutMenuOption{A::layer_distribute_bottom, C::distribute_bottom, "layer-distribute-bottom", "Bottom Edges", true},
        LayerLayoutMenuOption{A::layer_distribute_left, C::distribute_left, "layer-distribute-left", "Left Edges", true},
        LayerLayoutMenuOption{A::layer_distribute_horizontal_centers, C::distribute_horizontal_centers, "layer-distribute-h-center", "Horizontal Centers", true},
        LayerLayoutMenuOption{A::layer_distribute_right, C::distribute_right, "layer-distribute-right", "Right Edges", true},
        LayerLayoutMenuOption{A::layer_distribute_horizontal_gaps, C::distribute_horizontal_gaps, "layer-distribute-h-gaps", "Horizontally", true},
        LayerLayoutMenuOption{A::layer_distribute_vertical_gaps, C::distribute_vertical_gaps, "layer-distribute-v-gaps", "Vertically", true},
    };
}

// An unrecognized action has no layer-layout authority.
[[nodiscard]] constexpr std::optional<LayerLayoutCommand>
layer_layout_command_for_action(ui::Action action) noexcept
{
    for (const auto& option : layer_layout_menu_options())
        if (option.action == action) return option.command;
    return std::nullopt;
}

// This is availability only; exact content, locks and resource budgets are
// validated by Artwork at execution. No document data is retained.
struct LayerLayoutMenuState final {
    bool align = false;
    bool distribute = false;
    friend bool operator==(const LayerLayoutMenuState&, const LayerLayoutMenuState&) = default;
};
[[nodiscard]] constexpr LayerLayoutMenuState layer_layout_menu_state(
    std::size_t selected_count, bool pixel_selection, bool mask_target, bool group_target = false) noexcept
{
    // A selected group is one layout object, regardless of descendant count.
    if (group_target && selected_count) selected_count = 1;
    return {!mask_target && (selected_count >= 2 || (selected_count == 1 && pixel_selection)),
            !mask_target && selected_count >= 2};
}
} // namespace congregation::native

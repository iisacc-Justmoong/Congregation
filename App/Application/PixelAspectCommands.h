#pragma once

#include "Workspace/EditorBackend.h"
#include "PixelRatioBuiltins.h"
#include <iiSharedCanvas>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace congregation::native {

// A built-in menu choice owns no document or window state. The labels are
// rounded for display; the ratios retain the broadcast values used for edits.
struct PixelAspectPreset final {
    ui::Action action;
    std::string_view id;
    std::string_view title;
    iiSharedCanvas::DocumentPixelAspectRatio ratio;
};

// Return preset values directly without process-wide storage or ownership.
[[nodiscard]] constexpr auto pixel_aspect_presets() noexcept {
    constexpr auto defaults = builtin_pixel_ratios();
    constexpr std::array actions{ui::Action::pixel_aspect_square, ui::Action::pixel_aspect_ntsc,
        ui::Action::pixel_aspect_pal, ui::Action::pixel_aspect_ntsc_wide, ui::Action::pixel_aspect_hdv,
        ui::Action::pixel_aspect_pal_wide, ui::Action::pixel_aspect_anamorphic, ui::Action::pixel_aspect_dvcpro};
    static_assert(defaults.size() == actions.size());
    std::array<PixelAspectPreset, defaults.size()> result{};
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = {actions[i], defaults[i].id, defaults[i].title,
                     {defaults[i].numerator, defaults[i].denominator}};
    return result;
}

// Returns a value only for an implemented document preset action; the caller
// owns all mutation and determines when editing is permitted.
[[nodiscard]] constexpr std::optional<iiSharedCanvas::DocumentPixelAspectRatio>
pixel_aspect_ratio_for_action(ui::Action action) noexcept {
    for (const auto& preset : pixel_aspect_presets())
        if (preset.action == action) return preset.ratio;
    return std::nullopt;
}

// Cross multiplication fits in 64 bits for two unsigned 32-bit components.
// Equivalent, unreduced file metadata must select the same menu preset.
[[nodiscard]] constexpr bool equivalent_pixel_aspect(
    iiSharedCanvas::DocumentPixelAspectRatio a, iiSharedCanvas::DocumentPixelAspectRatio b) noexcept {
    return a.numerator && a.denominator && b.numerator && b.denominator &&
        std::uint64_t(a.numerator) * b.denominator == std::uint64_t(b.numerator) * a.denominator;
}
} // namespace congregation::native

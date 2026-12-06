#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <variant>

namespace congregation::native {
// Borrowed input to a synchronous, side-effect-free selection calculation.
// The caller owns the document and at most one non-null selection for the
// duration of the call, and serializes all changes to those values.
struct SelectionColorExpansionRequest final {
    const iiSharedCanvas::Document& document;
    std::string_view selected_layer;
    iiSharedCanvas::FrameIndex frame;
    const iiSharedCanvas::RasterMask* dense_selection;
    const iiSharedCanvas::TiledMask* tiled_selection;
    double tolerance;
    bool current_layer;
    bool antialias;
    bool contiguous;
    std::size_t maximum_pixels = 64ULL * 1024 * 1024;
    std::uint32_t maximum_unique_colors = 1000000;
    std::uint32_t maximum_color_checks = 200000000;
};
using ExpandedSelection = std::variant<iiSharedCanvas::RasterMask, iiSharedCanvas::TiledMask>;

// The application composes iiSharedCanvas sampling and iiPaintEngine's color
// calculation; this function retains no execution object or mutable state.
// A successful result owns its mask. Errors leave every input untouched, and
// the caller decides whether and when to publish it to selection history.
[[nodiscard]] std::expected<ExpandedSelection, std::string> expand_selection_colors(
    const SelectionColorExpansionRequest&);
} // namespace congregation::native

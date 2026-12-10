#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace congregation::native {

// A Figma illustration, not an engine brush preset or a selectable asset.
struct BrushStudy final {
    std::string_view group;
    std::string_view name;
    std::size_t preview;
};

// Order and preview variants follow the five six-item groups in the design.
inline constexpr std::array<BrushStudy, 30> brush_studies{{
    {"Round", "Hard Round", 0}, {"Round", "Soft Round", 1},
    {"Round", "Hard Round Pressure Size", 2}, {"Round", "Soft Round Pressure Size", 3},
    {"Round", "Hard Round Pressure Opacity", 4}, {"Round", "Soft Round Pressure Opacity", 5},
    {"Drawing", "Graphite Hard", 0}, {"Drawing", "Graphite Soft", 1},
    {"Drawing", "Mechanical Pencil", 2}, {"Drawing", "Charcoal Fine", 3},
    {"Drawing", "Charcoal Broad", 4}, {"Drawing", "Pastel", 5},
    {"Ink", "Fine Liner", 0}, {"Ink", "Technical Pen", 1},
    {"Ink", "Pressure Ink", 2}, {"Ink", "Brush Pen", 3},
    {"Ink", "Dry Ink", 4}, {"Ink", "Calligraphy Flat", 5},
    {"Paint", "Flat Paint", 0}, {"Paint", "Round Paint", 1},
    {"Paint", "Bristle Round", 2}, {"Paint", "Bristle Flat", 3},
    {"Paint", "Dry Brush", 4}, {"Paint", "Textured Oil", 5},
    {"Special", "Soft Airbrush", 0}, {"Special", "Hard Airbrush", 1},
    {"Special", "Stipple", 2}, {"Special", "Grain Spray", 3},
    {"Special", "Chalk", 4}, {"Special", "Marker", 5},
}};

} // namespace congregation::native

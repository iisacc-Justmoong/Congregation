#pragma once
#include <array>
#include <string_view>

namespace congregation::native {
// A segment identifies its designed panel and uses the corresponding LVUI icon.
struct InspectorSegment final { std::string_view icon, name; };
inline constexpr std::array<InspectorSegment, 21> inspector_segments{{
    {"tool", "Tool"}, {"generator-alt", "Generation"},
    {"panel-asset-library", "Asset Library"}, {"panel-brush-library", "Brush Library"},
    {"channel-mixer", "Channels"}, {"font", "Character"}, {"comment", "Comments"},
    {"license", "Contents Certificate"}, {"glyphs", "Glyph"}, {"panel-fill-gradient", "Gradient"},
    {"histogram", "Histogram"}, {"generalhistory", "History"}, {"statusinfoOutline", "Info"},
    {"texture", "Materials"}, {"navigator", "Navigator"}, {"paragraph-justify", "Paragraph"},
    {"path-direction", "Path"}, {"pattern", "Pattern"}, {"document-properties", "Document Properties"},
    {"custom-shape", "Shapes"}, {"document-history", "Version History"}
}};
// The document and asset actions address these stable Figma positions.
inline constexpr int inspector_tool = 0;
inline constexpr int inspector_generation = 1;
inline constexpr int inspector_assets = 2;
inline constexpr int inspector_brush_library = 3;
inline constexpr int inspector_glyph = 8;
inline constexpr int inspector_gradient = 9;
inline constexpr int inspector_histogram = 10;
inline constexpr int inspector_navigator = 14;
inline constexpr int inspector_document = 18;
} // namespace congregation::native

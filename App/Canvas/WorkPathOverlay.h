#pragma once
#include <Document/Document.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace congregation::native {
struct WorkPathOverlayRequest final {
    const iiSharedCanvas::VectorAsset& path;
    iiSharedCanvas::CanvasOrigin origin;
    AffineTransform transform;
    double view_x=0,view_y=0,scale_x=1,scale_y=1,view_width=0,view_height=0;
    int output_width=0,output_height=0;
    std::array<std::uint8_t,4> color{};
    std::size_t maximum_steps=0;
};
// A detached, transparent view overlay. Geometry is clipped before plotting;
// no document data is changed and excessive projection work fails explicitly.
[[nodiscard]] std::expected<std::vector<std::uint8_t>,std::string>
work_path_overlay(const WorkPathOverlayRequest&);
} // namespace congregation::native

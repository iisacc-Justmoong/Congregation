#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// Explicit caller policy bounds detection, geometry, output, and the one
// detached source-frame render. Zero limits reject rather than choose defaults.
struct ScannedPhotoLimits final {
    double background_tolerance=0, minimum_rectangularity=0;
    std::size_t minimum_component_pixels=0, maximum_pixels=0, maximum_photos=0;
    std::size_t maximum_boundary_points=0, maximum_geometry_comparisons=0;
    std::size_t maximum_output_pixels=0;
    std::uint64_t maximum_render_bytes=0;
};

// Pure preparation: the source and optional rectangular region are borrowed
// for this synchronous call. Results own new one-frame raster documents. The
// function performs no workspace transition or file access; unsupported inputs
// and budget failures return no partial set of documents.
[[nodiscard]] std::expected<std::vector<iiSharedCanvas::Document>,std::string>
plan_scanned_photos(const iiSharedCanvas::Document&,iiSharedCanvas::FrameIndex,
                    std::optional<iiSharedCanvas::CanvasRegion>,const ScannedPhotoLimits&);

} // namespace congregation::native

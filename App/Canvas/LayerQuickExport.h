#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {

// One independently exported layer or group. The caller resolves group
// membership and owns the identifiers; their order and lifetime are stable
// only for the duration of the synchronous export calculation.
struct QuickExportTarget {
    std::string label;
    std::vector<std::string> layer_ids;
};

// Explicit image options and allocation limit. JPEG quality -1 delegates to
// the installed SDK's default. The matte must be opaque. No preferences or
// ambient resources are read by the calculation.
struct QuickExportSettings {
    int quality = -1;
    std::uint32_t matte_argb = 0xffffffffU;
    std::size_t maximum_pixels = 64ULL * 1024 * 1024;
};

// A detached encoded asset, returned in request order. The label is not a
// filesystem path; the host chooses collision-safe filenames separately.
struct QuickExportImage {
    std::string label;
    iiSharedCanvas::CanvasRegion bounds;
    std::vector<std::uint8_t> bytes;
    std::vector<std::string> warnings;
};

// Resolve borrowed selection values to independent export targets. A selected
// group exports its descendants as one result; otherwise each explicitly
// selected layer becomes one result in caller-supplied order. Missing or
// duplicate identifiers and empty groups fail without modifying the document.
[[nodiscard]] std::expected<std::vector<QuickExportTarget>, std::string> quick_export_targets(
    const iiSharedCanvas::Document&, std::span<const std::string>, std::string_view group_id = {});

// Render and encode explicitly supplied targets on the requested frame. The
// caller owns and serializes the borrowed document. Empty, invalid, clipped
// without its base, over-budget or unencodable targets fail the whole request;
// this calculation performs no file I/O and never mutates document or history.
[[nodiscard]] std::expected<std::vector<QuickExportImage>, std::string> quick_export_jpg(
    const iiSharedCanvas::Document&, iiSharedCanvas::FrameIndex,
    std::span<const QuickExportTarget>, const QuickExportSettings&);

} // namespace congregation::native

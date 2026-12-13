#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace congregation::native {

// All inputs remain caller-owned and immutable for the synchronous capture.
// A missing selection requests the supplied finite canvas region or, when
// omitted, the full finite document. Callers supply at most one selection,
// keep borrowed data alive, and enforce the document's owner-thread discipline.
struct PatternCaptureRequest final {
    const iiSharedCanvas::Document& document;
    const iiSharedCanvas::RasterMask* dense_selection = nullptr;
    const iiSharedCanvas::TiledMask* tiled_selection = nullptr;
    iiSharedCanvas::FrameIndex frame = 0;
    std::uint32_t maximum_dimension = 0;
    std::size_t maximum_samples = 0;
    // With no selection, a host may choose one finite canvas within the
    // document domain. This detached value never grants access to a document.
    std::optional<iiSharedCanvas::CanvasRegion> unselected_region;
};

// A successful capture owns a single color tile and its document coordinates.
// It retains no document, selection, file handle or native window.
struct CapturedPattern final {
    iiSharedCanvas::CanvasRegion region;
    ::RasterLayer tile;
};

// Reject invalid frames, nonrectangular or feathered selections and requests
// exceeding the supplied bounds before exposing a partial result. The call
// does not mutate caller data or access files, windows or system resources;
// independent immutable requests can execute concurrently.
[[nodiscard]] std::expected<CapturedPattern, std::string>
capture_pattern(const PatternCaptureRequest& request);

} // namespace congregation::native

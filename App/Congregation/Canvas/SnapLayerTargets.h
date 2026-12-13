#pragma once

#include "LayerContentGeometry.h"
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// The owner may explicitly provide a rendered artboard measurement. It borrows
// immutable inputs synchronously and shares the caller's remaining pixel work;
// errors prevent publication of any target list.
using SnapArtboardBounds = std::expected<LayerContentBounds,std::string> (*)(
    const iiSharedCanvas::Document&,const iiSharedCanvas::Layer&,
    iiSharedCanvas::FrameIndex,std::uint64_t&);
// The caller owns the immutable document and exclusion strings and serializes
// mutation until the operation returns. Limits grant finite scan authority;
// an invalid frame or an exhausted budget produces no partial target list.
struct SnapLayerTargetRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    std::span<const std::string> excluded_layer_ids;
    std::uint64_t maximum_pixels;
    std::size_t maximum_layers;
    // Absent preserves the existing geometry-only contract and rejects visible
    // artboard targets; supplied by an owner that can render clipped content.
    SnapArtboardBounds artboard_bounds=nullptr;
};

// Detached world-coordinate content boundaries. They retain no references to
// the document and may be discarded after the owner ends a pointer gesture.
struct SnapLayerTargets final {
    std::vector<double> x;
    std::vector<double> y;
};

// Collect visible layer boundaries in document order, excluding the IDs
// supplied by the owner. Hidden ancestors and absent frames do not contribute;
// locking does not hide a target. Unsupported visible geometry is an error,
// so callers never commit a result based on a silently incomplete snapshot.
// This operation does not mutate input or access files, services or globals;
// independently owned immutable requests may run concurrently.
[[nodiscard]] std::expected<SnapLayerTargets, std::string>
collect_snap_layer_targets(const SnapLayerTargetRequest& request);
} // namespace congregation::native

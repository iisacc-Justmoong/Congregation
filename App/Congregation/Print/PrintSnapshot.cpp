#include "PrintSnapshot.h"
#include <Document/DocumentCloneTransaction.h>
#include <algorithm>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
// The caller keeps the source stable while the portable codec creates a
// detached value. No document, window, or device is retained afterwards.
std::expected<PrintDocumentSnapshot,std::string_view>
prepare_print_snapshot(const PrintSnapshotRequest& request) {
    using namespace iiSharedCanvas;
    if (!request.maximum_pixels || !request.maximum_snapshot_bytes ||
        request.document.canvasMode != CanvasMode::Finite ||
        request.frame >= request.document.timeline.frameCount)
        return std::unexpected("Printing requires a finite canvas, a valid frame, and explicit limits");
    if (request.region.extent.width <= 0 || request.region.extent.height <= 0)
        return std::unexpected("The print region is empty");

    const auto canvas = canvasRegion(request.document);
    const auto right = std::int64_t(request.region.origin.x) + request.region.extent.width;
    const auto bottom = std::int64_t(request.region.origin.y) + request.region.extent.height;
    if (request.region.origin.x < canvas.origin.x || request.region.origin.y < canvas.origin.y ||
        right > std::int64_t(canvas.origin.x) + canvas.extent.width ||
        bottom > std::int64_t(canvas.origin.y) + canvas.extent.height)
        return std::unexpected("The print region is outside the canvas");
    const auto pixels = std::uint64_t(request.region.extent.width) *
                        std::uint64_t(request.region.extent.height);
    if (pixels > request.maximum_pixels || pixels > std::numeric_limits<std::size_t>::max() / 4)
        return std::unexpected("The print region exceeds its pixel budget");

    // Limit both the serialized copy and the largest decoded raster allocation.
    // The SDK also applies its own independent structural and media limits.
    SerializationLimits limits;
    limits.maximumContainerBytes = std::min(limits.maximumContainerBytes, request.maximum_snapshot_bytes);
    limits.maximumEmbeddedCanvasBytes = std::min(limits.maximumEmbeddedCanvasBytes, request.maximum_snapshot_bytes);
    limits.maximumTotalRasterPixels = std::min(limits.maximumTotalRasterPixels, request.maximum_snapshot_bytes / 4);
    try {
        auto result = DocumentCloneTransaction{}(request.document, limits);
        if (!result.ok()) return std::unexpected("The document exceeds snapshot limits or cannot be cloned");
        return PrintDocumentSnapshot{std::move(result.document), request.frame, request.region};
    } catch (const std::exception&) {
        return std::unexpected("Cannot allocate or create the print snapshot");
    }
}
} // namespace congregation::native

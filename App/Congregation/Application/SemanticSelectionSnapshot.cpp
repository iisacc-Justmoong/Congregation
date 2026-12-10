#include "SemanticSelectionSnapshot.h"
#include <Document/DocumentCloneTransaction.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {

std::expected<SemanticSelectionSnapshot, std::string_view>
prepare_semantic_selection_snapshot(const SemanticSelectionSnapshotRequest& request) {
    using namespace iiSharedCanvas;
    const auto domain = canvasRegion(request.document);
    const auto region = request.region;
    constexpr auto upper = std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1;
    const auto valid = [upper](CanvasRegion value) {
        return value.extent.width > 0 && value.extent.height > 0 &&
            std::int64_t(value.origin.x) + value.extent.width <= upper &&
            std::int64_t(value.origin.y) + value.extent.height <= upper;
    };
    if (!request.maximum_dimension || !request.maximum_pixels || !request.maximum_snapshot_bytes ||
        request.frame >= request.document.timeline.frameCount || !valid(domain) || !valid(region) ||
        region.origin.x < domain.origin.x || region.origin.y < domain.origin.y ||
        std::int64_t(region.origin.x) + region.extent.width > std::int64_t(domain.origin.x) + domain.extent.width ||
        std::int64_t(region.origin.y) + region.extent.height > std::int64_t(domain.origin.y) + domain.extent.height ||
        std::uint32_t(region.extent.width) > request.maximum_dimension ||
        std::uint32_t(region.extent.height) > request.maximum_dimension ||
        std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height) > request.maximum_pixels)
        return std::unexpected("The selection frame, region or work limit is invalid");

    SerializationLimits limits;
    limits.maximumContainerBytes = std::min(limits.maximumContainerBytes, request.maximum_snapshot_bytes);
    limits.maximumEmbeddedCanvasBytes = std::min(limits.maximumEmbeddedCanvasBytes, request.maximum_snapshot_bytes);
    limits.maximumTotalRasterPixels = std::min(limits.maximumTotalRasterPixels, request.maximum_snapshot_bytes / 4);
    try {
        auto copy = DocumentCloneTransaction{}(request.document, limits);
        if (!copy.ok()) return std::unexpected("The document exceeds snapshot limits or cannot be cloned");
        return SemanticSelectionSnapshot{std::move(copy.document), request.frame, region};
    } catch (const std::exception&) {
        return std::unexpected("The document snapshot could not be allocated");
    }
}

} // namespace congregation::native

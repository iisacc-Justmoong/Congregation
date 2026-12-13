#include "PatternCapture.h"
#include "EmbeddedRenderBudget.h"
#include "SelectionCropBounds.h"

#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<CapturedPattern, std::string>
capture_pattern(const PatternCaptureRequest& request) {
    using namespace iiSharedCanvas;
    if (request.frame >= request.document.timeline.frameCount || request.maximum_dimension == 0 ||
        request.maximum_samples == 0 || (request.dense_selection && request.tiled_selection) ||
        (request.unselected_region && (request.dense_selection || request.tiled_selection)))
        return std::unexpected("The pattern source or work limit is invalid");
    try {
        const auto domain = canvasRegion(request.document);
        CanvasRegion selected = domain;
        if (request.dense_selection || request.tiled_selection) {
            auto bounds = selection_crop_bounds({domain, request.dense_selection,
                                                  request.tiled_selection, request.maximum_samples});
            if (!bounds) return std::unexpected(bounds.error());
            selected = *bounds;
        } else {
            if (request.document.canvasMode != CanvasMode::Finite)
                return std::unexpected("Select a rectangular area on an infinite canvas");
            if (request.unselected_region) selected = *request.unselected_region;
        }
        const auto width = selected.extent.width, height = selected.extent.height;
        const auto right = std::int64_t(selected.origin.x) + width;
        const auto bottom = std::int64_t(selected.origin.y) + height;
        const auto limit = std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1;
        if (width <= 0 || height <= 0 || selected.origin.x < domain.origin.x || selected.origin.y < domain.origin.y ||
            right > std::int64_t(domain.origin.x) + domain.extent.width ||
            bottom > std::int64_t(domain.origin.y) + domain.extent.height || std::uint32_t(width) > request.maximum_dimension ||
            std::uint32_t(height) > request.maximum_dimension || right > limit || bottom > limit ||
            std::uint64_t(width) * std::uint64_t(height) > request.maximum_samples)
            return std::unexpected("The pattern area exceeds its dimension or pixel limit");
        // A rectangular, unfeathered mask must cover every pixel within its
        // exact nonzero bounds. No mask is needed for the full finite canvas.
        if (request.dense_selection || request.tiled_selection) {
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    const auto world_x = selected.origin.x + x, world_y = selected.origin.y + y;
                    const auto alpha = request.tiled_selection
                        ? request.tiled_selection->coverage(world_x, world_y)
                        : request.dense_selection->alpha[
                            std::size_t(world_y - domain.origin.y) * std::size_t(domain.extent.width) +
                            std::size_t(world_x - domain.origin.x)];
                    if (alpha != 255) return std::unexpected("Select a rectangular area with no feathering");
                }
            }
        }
        EmbeddedRenderBudget embedded{request.maximum_samples};
        if (auto inspected = inspect_embedded_canvases(request.document, request.frame, embedded, 0); !inspected)
            return std::unexpected(inspected.error());
        auto rendered = renderFrameRegion(request.document, request.frame, selected,
                                          selected.extent, RasterSampling::Nearest);
        const auto count = std::size_t(width) * std::size_t(height);
        if (!rendered.ok() || rendered.pixels.width != width || rendered.pixels.height != height ||
            rendered.pixels.pixels.size() != count || rendered.origin != selected.origin)
            return std::unexpected("The pattern area could not be rendered completely");
        return CapturedPattern{selected, std::move(rendered.pixels)};
    } catch (const std::exception&) {
        return std::unexpected("The pattern could not be prepared");
    }
}
} // namespace congregation::native

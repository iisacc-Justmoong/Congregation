#include "LayerSvgExport.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <new>

namespace congregation::native {

std::expected<iiSharedCanvas::SelectedLayerSvgResult, std::string> layer_svg_export(
    const iiSharedCanvas::Document& document, std::string_view layer_id, iiSharedCanvas::FrameIndex frame,
    iiSharedCanvas::CanvasRegion region)
{
    using namespace iiSharedCanvas;
    constexpr std::uint64_t maximum_pixels = 16ULL * 1024 * 1024;
    if (layer_id.empty() || frame >= document.timeline.frameCount ||
        region.extent.width <= 0 || region.extent.height <= 0)
        return std::unexpected("Select a layer and a valid frame and canvas");
    // The SDK layer batch can own one full raster per document layer. Bound
    // that work as well as the selected result before requesting the render.
    const auto pixels = std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height);
    const auto layers = std::uint64_t(document.layers.size());
    if (layers >= maximum_pixels || pixels > maximum_pixels / (layers + 1))
        return std::unexpected("SVG export exceeds the render budget");
    try {
        const FrameRenderTileRequest request{region, region.extent, RasterSampling::Nearest};
        const auto batch = renderFrameLayers(document, frame, {request});
        if (!batch.ok()) return std::unexpected(batch.message.empty() ? "Cannot render the layer" : batch.message);
        const std::array ids{layer_id};
        auto selected = SelectedFrameComposite{}(batch, ids, {}, maximum_pixels);
        if (!selected.ok() || selected.tiles.size() != 1)
            return std::unexpected(selected.message.empty() ? "Cannot composite the layer" : selected.message);
        const auto& raster = selected.tiles.front().pixels;
        const std::array fallback{SvgLayerRasterFallback{layer_id, &raster}};
        MediaLimits limits;
        limits.maxPixelsPerFrame = maximum_pixels;
        limits.maxOutputBytes = 32ULL * 1024 * 1024;
        auto result = SelectedLayerSvgProjection{}(document, frame, ids, region, &raster, limits, fallback);
        if (!result.ok()) return std::unexpected(result.error);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for SVG export");
    }
}

} // namespace congregation::native

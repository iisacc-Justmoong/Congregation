#include "LayerContentBounds.h"
#include <Render/LayerRasterizationPass.h>
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

CanvasBoundsResult selected_layer_content_bounds(const Document& document, std::string_view id,
                                                  FrameIndex frame, CanvasRegion region,
                                                  std::size_t maximum_pixels)
{
    if (frame >= document.timeline.frameCount || region.extent.width <= 0 || region.extent.height <= 0 ||
        std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height) > maximum_pixels)
        return {{}, "The layer search area or frame exceeds the available bounds"};
    const auto found = std::find_if(document.layers.begin(), document.layers.end(),
        [&](const auto& layer) { return layerProperties(layer).id == id; });
    if (found == document.layers.end()) return {{}, "Select a layer to fit"};
    auto group = document.relations.groups.groupOf(id);
    std::size_t depth = 0;
    while (!group.empty()) {
        const auto* entry = document.relations.groups.find(group);
        if (!entry || !entry->visible || ++depth > document.relations.groups.groups().size())
            return {{}, "The selected layer group is hidden or invalid"};
        group = entry->parentId;
    }
    try {
        const FrameRenderTileRequest request{region, region.extent, RasterSampling::Nearest};
        const auto layer = renderFrameLayerTiles(document, frame,
            std::size_t(std::distance(document.layers.begin(), found)), {request});
        const auto raster = LayerRasterizationPass{}(layer, request, true);
        if (!raster.ok()) return {{}, raster.message};
        return TransparentBoundsScanner{}(raster.pixels, region.origin, 0, maximum_pixels);
    } catch (const std::bad_alloc&) {
        return {{}, "Insufficient memory to calculate layer bounds"};
    }
}
} // namespace congregation::native

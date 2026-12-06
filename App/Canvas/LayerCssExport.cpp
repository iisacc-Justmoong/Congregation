#include "LayerCssExport.h"

#include <new>
#include <variant>

namespace congregation::native {

std::expected<iiSharedCanvas::LayerCssResult, std::string> layer_css_export(
    const iiSharedCanvas::Document& document, std::string_view layer_id, iiSharedCanvas::FrameIndex frame)
{
    using namespace iiSharedCanvas;
    if (layer_id.empty() || frame >= document.timeline.frameCount)
        return std::unexpected("Select a layer and a valid frame");
    try {
        if (!validate(document).ok()) return std::unexpected("The document is invalid");
        const auto* selected = findLayer(document, std::string(layer_id));
        if (!selected || layerRole(*selected) != LayerRole::Artwork)
            return std::unexpected("Select an artwork layer");
        const auto* asset = resolveAssetAt(document, *selected, frame);
        if (!asset) return std::unexpected("The layer has no content at this frame");
        CanvasExtent extent;
        const FillLayerContent* fill = nullptr;
        if (const auto* raster = std::get_if<RasterAsset>(asset)) extent = {raster->pixels.width, raster->pixels.height};
        else if (const auto* vector = std::get_if<VectorAsset>(asset)) extent = vector->viewport;
        else if ((fill = std::get_if<FillLayerContent>(asset))) extent = fill->extent;
        else if (const auto* adjustment = std::get_if<AdjustmentLayerContent>(asset)) extent = adjustment->extent;
        else return std::unexpected("The layer does not have a finite CSS extent");

        // The encoder reports motion and artboard losses from the original
        // metadata while projecting the sampled properties in world space.
        auto properties = layerProperties(*selected);
        const auto sample = sampleLayerAt(document, *selected, frame);
        properties.visible = sample.visible;
        properties.opacity = sample.opacity;
        properties.transform = sample.transform;
        auto result = LayerCssEncoder{}(properties, extent, fill, &document.relations.groups);
        if (!result.ok()) return std::unexpected(result.error);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for CSS export");
    }
}

} // namespace congregation::native

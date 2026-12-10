#include "SelectionColorExpansion.h"
#include <Selection/SelectionOperations.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <new>
#include <type_traits>

namespace congregation::native {
using namespace iiSharedCanvas;

std::expected<ExpandedSelection, std::string> expand_selection_colors(const SelectionColorExpansionRequest& request)
{
    const auto& document = request.document;
    const CanvasRegion domain{canvasOrigin(document), document.extent};
    const auto count = std::uint64_t(domain.extent.width) * std::uint64_t(domain.extent.height);
    if (domain.extent.width <= 0 || domain.extent.height <= 0 || domain.extent.width > 16384 ||
        domain.extent.height > 16384 || count > request.maximum_pixels || count > 64ULL * 1024 * 1024 ||
        request.frame >= document.timeline.frameCount || !std::isfinite(request.tolerance) ||
        request.tolerance < 0 || request.tolerance > 1 || !request.maximum_unique_colors ||
        !request.maximum_color_checks)
        return std::unexpected("The selection, frame or color search exceeds its supported bounds");
    if ((!request.dense_selection && !request.tiled_selection) ||
        (request.dense_selection && request.tiled_selection))
        return std::unexpected("Select an area before expanding its colors");
    try {
        RasterMask input;
        if (request.dense_selection) {
            input = *request.dense_selection;
            if (input.extent != domain.extent || input.alpha.size() != count)
                return std::unexpected("The selection no longer matches the canvas");
        } else {
            if (request.tiled_selection->domain() != domain)
                return std::unexpected("The selection no longer matches the canvas");
            auto materialized = request.tiled_selection->materialize(domain);
            if (!materialized) return std::unexpected(materialized.error());
            input = std::move(*materialized);
        }
        if (std::ranges::none_of(input.alpha, [](auto coverage) { return coverage != 0; }))
            return std::unexpected("Select an area before expanding its colors");

        ::RasterLayer pixels;
        if (request.current_layer) {
            const auto found = std::find_if(document.layers.begin(), document.layers.end(), [&](const auto& layer) {
                return layerProperties(layer).id == request.selected_layer;
            });
            if (found == document.layers.end()) return std::unexpected("Select a layer to sample");
            auto frame = renderFrameLayerTiles(document, request.frame,
                std::size_t(std::distance(document.layers.begin(), found)), {{domain, domain.extent}});
            if (!frame.ok()) return std::unexpected(frame.message);
            if (!frame.visible || !frame.spatial || frame.tiles.size() != 1)
                return std::unexpected("The selected layer is not a visible image reference");
            pixels = std::move(frame.tiles.front().pixels);
        } else {
            auto frame = renderFrameRegion(document, request.frame, domain, domain.extent);
            if (!frame.ok()) return std::unexpected(frame.message);
            pixels = std::move(frame.pixels);
        }
        const DevicePixelRect bounds{{domain.origin.x, domain.origin.y}, domain.extent.width, domain.extent.height};
        RasterImageData image{bounds, std::move(pixels.pixels)};
        RasterSelectionData selection{bounds, input.alpha};
        SelectionColorExpansionOptions options;
        options.mode = request.contiguous ? SelectionColorExpansionMode::Contiguous : SelectionColorExpansionMode::Similar;
        options.metric = SelectionColorMetric::PremultipliedRGBA;
        options.connectivity = PixelConnectivity::Four;
        options.tolerance = request.tolerance;
        options.maximumUniqueColors = request.maximum_unique_colors;
        options.maximumColorComparisons = request.maximum_color_checks;
        auto expanded = SelectionColorExpansion{}.execute(image, selection, options);
        if (!expanded) return std::unexpected(expanded.error() == RasterOperationError::BudgetExceeded
            ? "Selection color expansion exceeded its work budget" : "Cannot expand the selected colors");

        if (request.antialias) {
            RasterMask added{domain.extent, std::vector<std::uint8_t>(input.alpha.size(), 0)};
            bool changed = false;
            for (std::size_t i = 0; i < added.alpha.size(); ++i)
                if (!input.alpha[i] && expanded->alpha[i]) { added.alpha[i] = 255; changed = true; }
            if (changed) {
                auto smooth = antialiasBinaryMask(added);
                if (!smooth.ok()) return std::unexpected(smooth.error);
                for (std::size_t i = 0; i < input.alpha.size(); ++i)
                    input.alpha[i] = std::max(input.alpha[i], smooth.mask.alpha[i]);
            }
        } else {
            input.alpha = std::move(expanded->alpha);
        }
        if (request.dense_selection) return ExpandedSelection{std::move(input)};
        auto tiled = TiledMask::fromRaster(domain, domain.origin, input);
        if (!tiled) return std::unexpected(tiled.error);
        return ExpandedSelection{std::move(*tiled)};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to expand the selected colors");
    }
}
} // namespace congregation::native

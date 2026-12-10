#include "VectorMaskRasterization.h"
#include "ShapeRasterization.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// A converted mask retains every control, so reject malformed controls
// before either copying geometry or asking the renderer for coverage.
bool valid_mask(const LayerMask& mask) noexcept {
    const auto unit = [](double value) { return std::isfinite(value) && value >= 0 && value <= 1; };
    const auto& t = mask.transform;
    const auto determinant = t.m11 * t.m22 - t.m12 * t.m21;
    return !mask.assetId.empty() && unit(mask.density) && unit(mask.outsideCoverage) &&
           std::isfinite(mask.featherRadius) && mask.featherRadius >= 0 && mask.featherRadius <= 128 &&
           static_cast<unsigned>(mask.channel) <= static_cast<unsigned>(MaskChannel::Alpha) &&
           std::isfinite(t.m11) && std::isfinite(t.m12) && std::isfinite(t.m21) && std::isfinite(t.m22) &&
           std::isfinite(t.translationX) && std::isfinite(t.translationY) &&
           std::isfinite(determinant) && determinant != 0;
}

// Shape preparation validates geometry more deeply. This inexpensive bound
// runs first so copying an untrusted asset cannot bypass the work limit.
bool bounded_geometry(const VectorAsset& asset, std::size_t work) noexcept {
    constexpr std::size_t maximum_commands = 250'000;
    if (asset.id.empty() || asset.id.size() > 4096 || (asset.paths.empty() && asset.shape) ||
        asset.paths.size() > work || asset.paths.size() > maximum_commands ||
        (asset.shape && (asset.shape->nodes.empty() || asset.shape->nodes.size() > 4096))) return false;
    auto remaining = std::min(work, maximum_commands);
    for (const auto& path : asset.paths) {
        if (path.commands.size() > remaining) return false;
        remaining -= path.commands.size();
    }
    return true;
}
} // namespace

std::expected<std::vector<RasterizedVectorMask>, std::string>
prepare_vector_mask_rasterization(const VectorMaskRasterizationRequest& request) {
    constexpr std::size_t maximum_layers = 1024;
    const auto count = request.layer_ids.size();
    if (count == 0 || count > maximum_layers || request.maximum_pixels < count || request.maximum_work < count ||
        request.maximum_history_bytes == 0)
        return std::unexpected("Select vector masks and provide nonzero batch limits");
    try {
        // Equal per-layer shares conservatively enforce both whole-batch
        // budgets without trusting or retaining mutable source data.
        const auto pixels_per_layer = request.maximum_pixels / count;
        const auto work_per_layer = request.maximum_work / count;
        std::set<std::string> seen, sources;
        auto remaining_history = request.maximum_history_bytes;
        const auto charge = [&](std::size_t count, std::size_t size) {
            if (size && count > remaining_history / size) return false;
            remaining_history -= count * size;
            return true;
        };
        std::vector<RasterizedVectorMask> result; result.reserve(count);
        for (const auto& id : request.layer_ids) {
            if (id.empty() || !seen.insert(id).second)
                return std::unexpected("Vector-mask layer identities must be unique");
            const auto* layer = findLayer(request.document, id);
            if (!layer || layerRole(*layer) != LayerRole::Artwork ||
                request.document.relations.locks.effective(request.document, id) != LayerLock::None)
                return std::unexpected("Each selected layer must be unlocked artwork");
            const auto& appearance = layerProperties(*layer).appearance;
            const auto& mask = appearance.vectorMask;
            if (!mask || !valid_mask(*mask)) return std::unexpected("The selected vector mask is unavailable or invalid");
            // Both old and new appearances may be retained in a history
            // transaction. Account for their owned mask and style metadata.
            if (!charge(2, sizeof(LayerAppearance)) || !charge(appearance.maskStack.size(), 2 * sizeof(LayerMaskEntry)) ||
                !charge(appearance.filters.size(), 2 * sizeof(LayerFilter)) ||
                !charge(appearance.styles.effects.size(), 2 * sizeof(LayerStyle)))
                return std::unexpected("Mask metadata exceeds the history limit");
            for (const auto& entry : appearance.maskStack)
                if (!charge(entry.id.size(), 2) || !charge(entry.name.size(), 2) || !charge(entry.mask.assetId.size(), 2))
                    return std::unexpected("Mask metadata exceeds the history limit");
            for (const auto& filter : appearance.filters)
                if (!charge(filter.name.size(), 2)) return std::unexpected("Mask metadata exceeds the history limit");
            const bool append = appearance.rasterMask.has_value();
            if (append && (!appearance.maskStackEnabled || appearance.maskStack.size() >= 4096))
                return std::unexpected("The existing pixel mask and mask stack cannot preserve another operand");
            const auto* source = findVectorAsset(request.document, mask->assetId);
            if (!source || source->viewport.width <= 0 || source->viewport.height <= 0 ||
                !bounded_geometry(*source, work_per_layer))
                return std::unexpected("The vector mask exceeds its geometry limit or is unavailable");
            if (sources.insert(source->id).second) {
                if (!charge(1, sizeof(VectorAsset)) || !charge(source->id.size(), 1) ||
                    !charge(source->paths.size(), sizeof(VectorPath)) ||
                    (source->shape && !charge(source->shape->nodes.size(), sizeof(ShapeExpressionNode))))
                    return std::unexpected("Source vector geometry exceeds the history limit");
                for (const auto& path : source->paths)
                    if (!charge(path.commands.size(), sizeof(PathCommand)))
                        return std::unexpected("Source vector geometry exceeds the history limit");
            }
            const auto width = static_cast<std::size_t>(source->viewport.width);
            const auto height = static_cast<std::size_t>(source->viewport.height);
            if (height > pixels_per_layer / width || !charge(width * height, 2 * sizeof(std::uint32_t)))
                return std::unexpected("Raster mask pixels exceed the batch or history limit");

            // An empty vector viewport has zero native coverage; its outside
            // coverage and other mask controls remain on the replacement.
            if (source->paths.empty()) {
                result.push_back({id, source->id, *mask,
                                  makeRasterLayer(source->viewport.width, source->viewport.height, 0), append});
                continue;
            }

            // FrameRenderer treats vector masks as opaque white geometry,
            // irrespective of source paint. An isolated white copy makes the
            // existing vector renderer produce the same native-grid coverage.
            auto white = *source;
            for (auto& path : white.paths) {
                if (path.fill) path.fill->argb = 0xffffffffU;
                if (path.stroke) path.stroke->paint.argb = 0xffffffffU;
            }
            if (white.shape) white.shape->color = 0xffffffffU;
            Document detached; detached.formatVersion = request.document.formatVersion; detached.extent = white.viewport;
            detached.assets.emplace_back(std::move(white));
            detached.layers.emplace_back(StaticVectorLayer{{"mask-geometry", "Mask"}, StaticSource{source->id}});
            const std::vector<std::string> geometry{"mask-geometry"};
            auto rendered = prepare_shape_rasterization({detached, geometry, pixels_per_layer, work_per_layer});
            if (!rendered) return std::unexpected(rendered.error());
            if (rendered->size() != 1 || rendered->front().density_x != 1 || rendered->front().density_y != 1)
                return std::unexpected("The mask could not be sampled on its native pixel grid");
            result.push_back({id, source->id, *mask, std::move(rendered->front().pixels), append});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the selected vector masks");
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

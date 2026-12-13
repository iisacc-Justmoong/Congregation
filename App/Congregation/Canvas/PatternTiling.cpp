#include "PatternTiling.h"
#include "SelectionCropBounds.h"

#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<TiledPattern, std::string>
tile_pattern(const PatternTilingRequest& request) {
    using namespace iiSharedCanvas;
    const auto& tile = request.tile;
    if (tile.width <= 0 || tile.height <= 0 ||
        std::uint64_t(tile.width) * std::uint64_t(tile.height) != tile.pixels.size() ||
        request.maximum_samples == 0 || (request.dense_selection && request.tiled_selection))
        return std::unexpected("The pattern tile or work limit is invalid");
    try {
        const auto& domain = request.domain;
        CanvasRegion region = domain;
        if (request.dense_selection || request.tiled_selection) {
            auto bounds = selection_crop_bounds({domain, request.dense_selection,
                                                  request.tiled_selection, request.maximum_samples});
            if (!bounds) return std::unexpected(bounds.error());
            region = *bounds;
        }
        const auto width = region.extent.width, height = region.extent.height;
        const auto right = std::int64_t(region.origin.x) + width;
        const auto bottom = std::int64_t(region.origin.y) + height;
        const auto limit = std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1;
        if (width <= 0 || height <= 0 || right > limit || bottom > limit ||
            std::uint64_t(width) * std::uint64_t(height) > request.maximum_samples)
            return std::unexpected("The pattern application exceeds its pixel budget");
        auto result = makeRasterLayer(width, height, 0);
        if (result.width != width || result.height != height ||
            result.pixels.size() != std::size_t(width) * std::size_t(height))
            return std::unexpected("The pattern result could not be allocated");
        const auto origin = request.pattern_origin.value_or(domain.origin);
        const auto wrap = [](std::int64_t coordinate, int size) {
            const auto remainder = coordinate % size;
            return std::size_t(remainder < 0 ? remainder + size : remainder);
        };
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto world_x = region.origin.x + x, world_y = region.origin.y + y;
                const auto tile_x = wrap(std::int64_t(world_x) - origin.x, tile.width);
                const auto tile_y = wrap(std::int64_t(world_y) - origin.y, tile.height);
                auto pixel = tile.pixels[tile_y * std::size_t(tile.width) + tile_x];
                if (request.dense_selection || request.tiled_selection) {
                    const auto coverage = request.tiled_selection
                        ? request.tiled_selection->coverage(world_x, world_y)
                        : request.dense_selection->alpha[
                            std::size_t(world_y - domain.origin.y) * std::size_t(domain.extent.width) +
                            std::size_t(world_x - domain.origin.x)];
                    const auto alpha = ((pixel >> 24U) * std::uint32_t(coverage) + 127U) / 255U;
                    pixel = (pixel & 0x00ffffffU) | (alpha << 24U);
                }
                result.pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)] = pixel;
            }
        }
        return TiledPattern{region, std::move(result)};
    } catch (const std::exception&) {
        return std::unexpected("The pattern could not be tiled");
    }
}
} // namespace congregation::native

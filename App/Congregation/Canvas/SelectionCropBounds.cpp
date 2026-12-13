#include "SelectionCropBounds.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace congregation::native {
using iiSharedCanvas::CanvasRegion;

std::expected<CanvasRegion, std::string>
selection_crop_bounds(const SelectionCropBoundsRequest& request)
{
    const auto& domain = request.domain;
    const auto width = domain.extent.width, height = domain.extent.height;
    if (width <= 0 || height <= 0 || request.maximum_samples < 4 ||
        bool(request.dense) == bool(request.tiled))
        return std::unexpected("Select pixels before cropping the image");
    const auto domain_right = std::int64_t(domain.origin.x) + width;
    const auto domain_bottom = std::int64_t(domain.origin.y) + height;
    const auto coordinate_limit = std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1;
    if (domain_right > coordinate_limit || domain_bottom > coordinate_limit)
        return std::unexpected("Selection coordinates exceed the supported range");

    CanvasRegion candidate = domain;
    if (request.dense) {
        if (request.dense->extent != domain.extent ||
            std::uint64_t(width) * std::uint64_t(height) != request.dense->alpha.size())
            return std::unexpected("Selection no longer matches the canvas");
    } else {
        if (!*request.tiled || request.tiled->domain() != domain)
            return std::unexpected("Selection no longer matches the canvas");
        const auto bounds = request.tiled->nonzeroBounds();
        if (!bounds) return std::unexpected("The selection contains no pixels");
        candidate = *bounds;
    }

    const auto left = std::int64_t(candidate.origin.x);
    const auto top = std::int64_t(candidate.origin.y);
    const auto right = left + candidate.extent.width;
    const auto bottom = top + candidate.extent.height;
    if (candidate.extent.width <= 0 || candidate.extent.height <= 0 ||
        left < domain.origin.x || top < domain.origin.y ||
        right > domain_right || bottom > domain_bottom)
        return std::unexpected("Selection bounds do not match the canvas");

    const auto coverage = [&](std::int64_t x, std::int64_t y) {
        if (request.tiled)
            return request.tiled->coverage(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y));
        const auto offset = std::size_t(y - domain.origin.y) * std::size_t(width) +
                            std::size_t(x - domain.origin.x);
        return request.dense->alpha[offset];
    };
    const auto count = std::uint64_t(candidate.extent.width) * std::uint64_t(candidate.extent.height);
    if (count > request.maximum_samples) {
        // A selected pixel at every corner proves each conservative edge is
        // exact, without traversing an enormous uniformly selected canvas.
        if (coverage(left, top) && coverage(right - 1, top) &&
            coverage(left, bottom - 1) && coverage(right - 1, bottom - 1))
            return candidate;
        return std::unexpected("Selection bounds exceed the crop work budget");
    }

    auto min_x = right, min_y = bottom, max_x = left - 1, max_y = top - 1;
    for (auto y = top; y < bottom; ++y) {
        for (auto x = left; x < right; ++x) {
            if (!coverage(x, y)) continue;
            min_x = std::min(min_x, x); min_y = std::min(min_y, y);
            max_x = std::max(max_x, x); max_y = std::max(max_y, y);
        }
    }
    if (max_x < min_x || max_y < min_y)
        return std::unexpected("The selection contains no pixels");
    return CanvasRegion{{static_cast<int>(min_x), static_cast<int>(min_y)},
                        {static_cast<int>(max_x - min_x + 1), static_cast<int>(max_y - min_y + 1)}};
}

} // namespace congregation::native

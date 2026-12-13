#include "GenerationSelection.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace congregation::native {
std::expected<GenerationSource, std::string> prepare_generation_selection(
    iiSharedCanvas::CanvasRegion domain, iiSharedCanvas::CanvasRegion region,
    std::vector<std::uint8_t> rgba, const PixelSelectionIdentity& selection,
    std::size_t maximum_pixels) {
    const auto x = std::int64_t(region.origin.x) - domain.origin.x;
    const auto y = std::int64_t(region.origin.y) - domain.origin.y;
    const auto w = std::int64_t(region.extent.width), h = std::int64_t(region.extent.height);
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > domain.extent.width || y + h > domain.extent.height ||
        std::uint64_t(w) * std::uint64_t(h) > maximum_pixels ||
        std::uint64_t(w) * std::uint64_t(h) > std::numeric_limits<std::size_t>::max() / 4 ||
        rgba.size() != std::size_t(w * h) * 4 || bool(selection.dense) == bool(selection.tiled))
        return std::unexpected("The selection source or its bounds are invalid");
    try {
        std::vector<std::uint8_t> alpha;
        if (selection.tiled) {
            auto mask = selection.tiled->materialize(region);
            if (!mask) return std::unexpected(mask.error());
            alpha = std::move(mask->alpha);
        } else {
            const auto& mask = *selection.dense;
            const auto dw = std::int64_t(domain.extent.width), dh = std::int64_t(domain.extent.height);
            if (dw <= 0 || dh <= 0 || mask.extent != domain.extent ||
                std::uint64_t(dw) * std::uint64_t(dh) != mask.alpha.size())
                return std::unexpected("The dense selection does not match the canvas");
            alpha.resize(std::size_t(w * h));
            for (std::int64_t row = 0; row < h; ++row)
                std::copy_n(mask.alpha.begin() + std::size_t((y + row) * dw + x), std::size_t(w),
                            alpha.begin() + std::size_t(row * w));
        }
        if (alpha.size() != std::size_t(w * h) ||
            std::ranges::none_of(alpha, [](auto value) { return value != 0; }))
            return std::unexpected("Select a nonempty pixel region to inpaint");
        return GenerationSource{int(w), int(h), std::move(rgba), std::move(alpha)};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot prepare the selection: ") + error.what());
    }
}
}

#include "SemanticSelection.h"
#include "EmbeddedRenderBudget.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {
// Widen all endpoint arithmetic before checking containment. The end is
// exclusive, so one past INT32_MAX is the largest representable boundary.
bool contains_region(iiSharedCanvas::CanvasRegion domain, iiSharedCanvas::CanvasRegion region) {
    const auto valid = [](iiSharedCanvas::CanvasRegion value) {
        constexpr auto upper = std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1;
        return value.extent.width > 0 && value.extent.height > 0 &&
            std::int64_t(value.origin.x) + value.extent.width <= upper &&
            std::int64_t(value.origin.y) + value.extent.height <= upper;
    };
    return valid(domain) && valid(region) && region.origin.x >= domain.origin.x &&
        region.origin.y >= domain.origin.y &&
        std::int64_t(region.origin.x) + region.extent.width <= std::int64_t(domain.origin.x) + domain.extent.width &&
        std::int64_t(region.origin.y) + region.extent.height <= std::int64_t(domain.origin.y) + domain.extent.height;
}
} // namespace

std::expected<SemanticSelectionImage, std::string>
capture_semantic_selection(const SemanticSelectionCaptureRequest& request) {
    using namespace iiSharedCanvas;
    const auto domain = canvasRegion(request.document);
    const auto& region = request.region;
    if (!request.maximum_dimension || !request.maximum_pixels ||
        request.frame >= request.document.timeline.frameCount || !contains_region(domain, region) ||
        std::uint32_t(region.extent.width) > request.maximum_dimension ||
        std::uint32_t(region.extent.height) > request.maximum_dimension ||
        std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height) > request.maximum_pixels ||
        std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height) >
            std::numeric_limits<std::size_t>::max() / 4)
        return std::unexpected("The semantic selection capture or work limit is invalid");
    try {
        EmbeddedRenderBudget embedded{request.maximum_pixels};
        if (auto checked = inspect_embedded_canvases(request.document, request.frame, embedded, 0); !checked)
            return std::unexpected(checked.error());
        auto frame = renderFrameRegion(request.document, request.frame, region, region.extent, RasterSampling::Nearest);
        const auto count = std::size_t(region.extent.width) * std::size_t(region.extent.height);
        if (!frame.ok() || frame.origin != region.origin || frame.pixels.width != region.extent.width ||
            frame.pixels.height != region.extent.height || frame.pixels.pixels.size() != count)
            return std::unexpected("The visible selection source could not be rendered completely");
        ii::visual::image::Image image{std::uint32_t(region.extent.width), std::uint32_t(region.extent.height),
                                      std::vector<std::uint8_t>(count * 4), {}};
        for (std::size_t i = 0; i < count; ++i) {
            const auto pixel = frame.pixels.pixels[i];
            image.rgba[i * 4] = std::uint8_t(pixel >> 16);
            image.rgba[i * 4 + 1] = std::uint8_t(pixel >> 8);
            image.rgba[i * 4 + 2] = std::uint8_t(pixel);
            image.rgba[i * 4 + 3] = std::uint8_t(pixel >> 24);
        }
        return SemanticSelectionImage{region, std::move(image)};
    } catch (const std::exception&) {
        return std::unexpected("The semantic selection source could not be prepared");
    }
}

std::expected<SemanticSelectionMask, std::string>
plan_semantic_mask(const SemanticSelectionMaskRequest& request) {
    using namespace iiSharedCanvas;
    const auto& region = request.region;
    const auto count = std::uint64_t(request.result.width) * request.result.height;
    if (!request.maximum_pixels || !contains_region(request.domain, region) ||
        request.result.width != std::uint32_t(region.extent.width) ||
        request.result.height != std::uint32_t(region.extent.height) ||
        count > request.maximum_pixels || count != request.result.values.size() ||
        std::ranges::none_of(request.result.values, [](std::uint8_t value) { return value != 0; }))
        return std::unexpected("The inferred selection mask or work limit is invalid");
    try {
        if (request.tiled) {
            RasterMask local{region.extent, request.result.values};
            auto result = TiledMask::fromRaster(request.domain, region.origin, local, 0, request.tile_limits);
            if (!result) return std::unexpected(result.error);
            return SemanticSelectionMask{std::nullopt, std::move(result.mask)};
        }
        const auto total = std::uint64_t(request.domain.extent.width) * std::uint64_t(request.domain.extent.height);
        if (total > request.maximum_pixels || total > std::numeric_limits<std::size_t>::max())
            return std::unexpected("The dense selection exceeds the supplied work limit");
        RasterMask result{request.domain.extent, std::vector<std::uint8_t>(std::size_t(total), 0)};
        const auto x = std::size_t(std::int64_t(region.origin.x) - request.domain.origin.x);
        const auto y = std::size_t(std::int64_t(region.origin.y) - request.domain.origin.y);
        for (std::size_t row = 0; row < request.result.height; ++row)
            std::copy_n(request.result.values.begin() + row * request.result.width, request.result.width,
                        result.alpha.begin() + (y + row) * std::size_t(request.domain.extent.width) + x);
        return SemanticSelectionMask{std::move(result), std::nullopt};
    } catch (const std::exception&) {
        return std::unexpected("The inferred selection mask could not be prepared");
    }
}

} // namespace congregation::native

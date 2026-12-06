#include "SampledBrush.h"
#include "EmbeddedRenderBudget.h"
#include "SelectionCropBounds.h"
#include "Tools/BrushLimits.h"

#include <Brush/BrushPresetCapture.h>
#include <iiSDKCore/Core/Text/Utf8.h>
#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

namespace congregation::native {
std::expected<SampledBrush, std::string>
capture_sampled_brush(const SampledBrushRequest& request) {
    using namespace iiSharedCanvas;
    // Photoshop's image-tip contract limits both dimensions to 2,500 pixels.
    // The caller may impose a smaller limit, but cannot expand that contract.
    if (request.name.empty() || request.name.find_first_not_of(" \t\r\n") == std::string_view::npos ||
        request.name.size() > 8192 ||
        request.name.find('\0') != std::string_view::npos || !ii::core::valid_utf8(request.name))
        return std::unexpected("Enter a valid brush preset name");
    if (request.frame >= request.document.timeline.frameCount || request.maximum_dimension == 0 ||
        request.maximum_samples == 0)
        return std::unexpected("The brush frame or work limit is invalid");
    try {
        const auto domain = canvasRegion(request.document);
        const auto selected = selection_crop_bounds({domain, request.dense_selection,
                                                       request.tiled_selection, request.maximum_samples});
        if (!selected)
            return std::unexpected("The selected pixels are empty, invalid or exceed the work limit");
        const auto width = selected->extent.width, height = selected->extent.height;
        const auto limit = std::min(request.maximum_dimension, sampled_brush_tip_maximum);
        if (width <= 0 || height <= 0 || std::uint32_t(width) > limit || std::uint32_t(height) > limit ||
            std::uint64_t(width) * std::uint64_t(height) > request.maximum_samples)
            return std::unexpected("The selected brush tip exceeds its dimension or pixel limit");
        EmbeddedRenderBudget embedded{request.maximum_samples};
        if (auto inspected = inspect_embedded_canvases(request.document, request.frame, embedded, 0); !inspected)
            return std::unexpected(inspected.error());
        auto rendered = renderFrameRegion(request.document, request.frame, *selected,
                                          selected->extent, RasterSampling::Nearest);
        const auto count = std::size_t(width) * std::size_t(height);
        if (!rendered.ok() || rendered.pixels.width != width || rendered.pixels.height != height ||
            rendered.pixels.pixels.size() != count || rendered.origin != selected->origin)
            return std::unexpected("The selected image could not be rendered completely");
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto world_x = selected->origin.x + x, world_y = selected->origin.y + y;
                const auto mask = request.tiled_selection
                    ? request.tiled_selection->coverage(world_x, world_y)
                    : request.dense_selection->alpha[
                        std::size_t(world_y - domain.origin.y) * std::size_t(domain.extent.width) +
                        std::size_t(world_x - domain.origin.x)];
                auto& pixel = rendered.pixels.pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)];
                const auto alpha = ((pixel >> 24U) * std::uint32_t(mask) + 127U) / 255U;
                pixel = (pixel & 0x00ffffffU) | (alpha << 24U);
            }
        }
        RasterImageData image{{{selected->origin.x, selected->origin.y}, width, height},
                              std::move(rendered.pixels.pixels)};
        auto preset = request.base;
        preset.name = std::string(request.name);
        preset.size = static_cast<float>(std::max(width, height));
        auto captured = BrushPresetCapture{}.execute(preset, &image, BrushTipCaptureMode::InvertedLuminance);
        if (!captured) return std::unexpected("The sampled brush settings are invalid");
        return SampledBrush{std::move(*captured), *selected};
    } catch (const std::exception&) {
        return std::unexpected("The sampled brush could not be prepared");
    }
}
} // namespace congregation::native

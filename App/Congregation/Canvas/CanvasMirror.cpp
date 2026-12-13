#include "CanvasMirror.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace congregation::native {
namespace {
// Every rectangle uses logical widget coordinates. Mirroring the right edge
// to the new left preserves nonnegative size and does not clip the caller.
bool mirror_rectangle(ii::gui::Rect& rectangle, double width)
{
    if (!std::isfinite(rectangle.x) || !std::isfinite(rectangle.y) ||
        !std::isfinite(rectangle.width) || !std::isfinite(rectangle.height) ||
        rectangle.width < 0 || rectangle.height < 0) return false;
    const double left = width - rectangle.x - rectangle.width;
    if (!std::isfinite(left) || std::abs(left) > std::numeric_limits<float>::max()) return false;
    rectangle.x = static_cast<float>(left);
    return true;
}

// Preserve immutable sRGB/straight-alpha bytes while reversing the pixel order
// within each row. Weak entries allow the owner and renderer to retire images
// independently, while a still-present source and result reuse GPU cache keys.
std::expected<std::shared_ptr<const ii::gui::RasterImage>, std::string>
mirror_image(const std::shared_ptr<const ii::gui::RasterImage>& image, CanvasMirrorCache& cache)
{
    if (!image || image->width() <= 1) return image;
    const auto found = cache.entries.find(image.get());
    if (found != cache.entries.end() && found->second.source.lock() == image)
        if (auto reflected = found->second.reflected.lock()) return reflected;
    const auto width = image->width(), height = image->height();
    const auto bytes = image->rgba();
    if (std::uint64_t(width) * height * 4 != bytes.size())
        return std::unexpected("Invalid canvas image storage");
    std::vector<std::uint8_t> pixels(bytes.begin(), bytes.end());
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width / 2; ++x) {
            const auto first = (std::size_t(y) * width + x) * 4;
            const auto second = (std::size_t(y) * width + (width - 1 - x)) * 4;
            for (std::size_t channel = 0; channel < 4; ++channel)
                std::swap(pixels[first + channel], pixels[second + channel]);
        }
    }
    auto reflected = ii::gui::rgba_image(width, height, std::move(pixels),
                                         ii::gui::ImageBudget{std::uint64_t(width) * height});
    if (!reflected) return std::unexpected(reflected.error().message);
    cache.entries[image.get()] = {image, *reflected};
    return std::move(*reflected);
}
} // namespace

std::expected<ii::gui::WidgetDrawing, std::string>
mirror_canvas_drawing(const ii::gui::WidgetDrawing& source, double viewport_width,
                      CanvasMirrorCache& cache)
{
    if (!std::isfinite(viewport_width) || viewport_width <= 0 ||
        viewport_width > std::numeric_limits<float>::max())
        return std::unexpected("Invalid view width");
    try {
        std::erase_if(cache.entries, [](const auto& item) {
            return item.second.source.expired() || item.second.reflected.expired();
        });
        auto result = source;
        for (auto& panel : result.panels)
            if (!mirror_rectangle(panel.bounds, viewport_width)) return std::unexpected("Invalid canvas panel geometry");
        for (auto& text : result.texts) {
            if (!mirror_rectangle(text.bounds, viewport_width) ||
                (text.clip && !mirror_rectangle(*text.clip, viewport_width)))
                return std::unexpected("Invalid canvas text geometry");
            if (text.alignment == ii::gui::TextAlignment::left) text.alignment = ii::gui::TextAlignment::right;
            else if (text.alignment == ii::gui::TextAlignment::right) text.alignment = ii::gui::TextAlignment::left;
        }
        for (auto& image : result.images) {
            if (!mirror_rectangle(image.bounds, viewport_width) || !std::isfinite(image.source.x) ||
                !std::isfinite(image.source.width)) return std::unexpected("Invalid canvas image geometry");
            const double source_x = 1.0 - image.source.x - image.source.width;
            if (!std::isfinite(source_x) || std::abs(source_x) > std::numeric_limits<float>::max())
                return std::unexpected("Invalid canvas image source");
            image.source.x = static_cast<float>(source_x);
            auto reflected = mirror_image(image.image, cache);
            if (!reflected) return std::unexpected(reflected.error());
            image.image = std::move(*reflected);
        }
        if (result.backdrop) {
            auto& backdrop = *result.backdrop;
            if (!mirror_rectangle(backdrop.bounds, viewport_width) ||
                !mirror_rectangle(backdrop.underlay_bounds, viewport_width))
                return std::unexpected("Invalid canvas backdrop geometry");
            auto mask = mirror_image(backdrop.mask, cache);
            auto underlay = mirror_image(backdrop.underlay, cache);
            if (!mask) return std::unexpected(mask.error());
            if (!underlay) return std::unexpected(underlay.error());
            backdrop.mask = std::move(*mask); backdrop.underlay = std::move(*underlay);
        }
        if (result.shadow) {
            if (!mirror_rectangle(result.shadow->bounds, viewport_width))
                return std::unexpected("Invalid canvas shadow geometry");
            auto mask = mirror_image(result.shadow->mask, cache);
            if (!mask) return std::unexpected(mask.error());
            result.shadow->mask = std::move(*mask);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to mirror the canvas view");
    }
}
} // namespace congregation::native

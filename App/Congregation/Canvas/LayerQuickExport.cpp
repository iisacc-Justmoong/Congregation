#include "LayerQuickExport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// The controller passes a bounded world region and owns the returned pixels.
// SDK rendering and compositing are synchronous and do not mutate the source.
[[nodiscard]] std::expected<RasterLayer, std::string> render_selected(
    const Document& document, FrameIndex frame, const QuickExportTarget& target,
    CanvasRegion region, std::size_t budget)
{
    const FrameRenderTileRequest request{region, region.extent, RasterSampling::Nearest};
    auto batch = renderFrameLayers(document, frame, {request});
    if (!batch.ok()) return std::unexpected(batch.message.empty() ? "Cannot render the selected layers" : batch.message);
    std::vector<std::string_view> ids;
    ids.reserve(target.layer_ids.size());
    for (const auto& id : target.layer_ids) ids.push_back(id);
    auto selected = SelectedFrameComposite{}(batch, ids, {}, budget);
    if (!selected.ok() || selected.tiles.size() != 1)
        return std::unexpected(selected.message.empty() ? "Cannot composite the selected layers" : selected.message);
    return std::move(selected.tiles.front().pixels);
}

// Keep a half-open union in document coordinates. Canvas validation has
// already constrained the outer view; arithmetic remains widened until cast.
[[nodiscard]] CanvasRegion unite(CanvasRegion a, CanvasRegion b) noexcept
{
    const auto left = std::min<std::int64_t>(a.origin.x, b.origin.x);
    const auto top = std::min<std::int64_t>(a.origin.y, b.origin.y);
    const auto right = std::max(std::int64_t(a.origin.x) + a.extent.width,
                                std::int64_t(b.origin.x) + b.extent.width);
    const auto bottom = std::max(std::int64_t(a.origin.y) + a.extent.height,
                                 std::int64_t(b.origin.y) + b.extent.height);
    return {{static_cast<std::int32_t>(left), static_cast<std::int32_t>(top)},
            {static_cast<std::int32_t>(right - left), static_cast<std::int32_t>(bottom - top)}};
}

// Deliver non-overlapping tiles to the external orchestration in row order.
// The view and step are validated by the caller; no external state is accessed.
template<class Visitor>
[[nodiscard]] std::expected<void, std::string> visit_tiles(CanvasRegion view, int step, Visitor visitor)
{
    for (std::int64_t y = 0; y < view.extent.height; y += step) {
        for (std::int64_t x = 0; x < view.extent.width; x += step) {
            const CanvasRegion tile{{static_cast<std::int32_t>(std::int64_t(view.origin.x) + x),
                                     static_cast<std::int32_t>(std::int64_t(view.origin.y) + y)},
                                    {static_cast<std::int32_t>(std::min<std::int64_t>(step, view.extent.width - x)),
                                     static_cast<std::int32_t>(std::min<std::int64_t>(step, view.extent.height - y))}};
            if (auto result = visitor(tile); !result) return std::unexpected(result.error());
        }
    }
    return {};
}
} // namespace

std::expected<std::vector<QuickExportTarget>, std::string> quick_export_targets(
    const iiSharedCanvas::Document& document, std::span<const std::string> selected,
    std::string_view group_id)
{
    using namespace iiSharedCanvas;
    try {
        if (!group_id.empty()) {
            const auto* group = document.relations.groups.find(group_id);
            if (!group) return std::unexpected("The selected layer group no longer exists");
            QuickExportTarget target{group->name.empty() ? "Group" : group->name, {}};
            for (const auto& layer : document.layers) {
                const auto& properties = layerProperties(layer);
                const auto member = document.relations.groups.groupOf(properties.id);
                if (!member.empty() && document.relations.groups.descendsFrom(member, group_id))
                    target.layer_ids.push_back(properties.id);
            }
            if (target.layer_ids.empty()) return std::unexpected("The selected layer group is empty");
            std::vector<QuickExportTarget> result;
            result.push_back(std::move(target));
            return result;
        }
        if (selected.empty()) return std::unexpected("Select at least one layer to export");
        std::unordered_set<std::string_view> seen;
        std::vector<QuickExportTarget> result;
        result.reserve(selected.size());
        for (const auto& id : selected) {
            const auto* layer = findLayer(document, id);
            if (id.empty() || !seen.insert(id).second || !layer)
                return std::unexpected("The selected layer list is invalid");
            const auto& properties = layerProperties(*layer);
            result.push_back({properties.name.empty() ? "Layer" : properties.name, {id}});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the layer selection");
    }
}

std::expected<std::vector<QuickExportImage>, std::string> quick_export_jpg(
    const iiSharedCanvas::Document& document, iiSharedCanvas::FrameIndex frame,
    std::span<const QuickExportTarget> targets, const QuickExportSettings& settings)
{
    using namespace iiSharedCanvas;
    if (targets.empty() || frame >= document.timeline.frameCount || settings.maximum_pixels == 0 ||
        (settings.quality != -1 && (settings.quality < 0 || settings.quality > 100)) ||
        (settings.matte_argb >> 24) != 255)
        return std::unexpected("Invalid quick export request or settings");
    const auto view = documentViewRegion(document);
    if (view.extent.width <= 0 || view.extent.height <= 0 ||
        std::uint64_t(view.extent.width) * std::uint64_t(view.extent.height) > settings.maximum_pixels ||
        std::int64_t(view.origin.x) + view.extent.width > std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1 ||
        std::int64_t(view.origin.y) + view.extent.height > std::int64_t(std::numeric_limits<std::int32_t>::max()) + 1)
        return std::unexpected("The canvas exceeds the quick export budget");
    try {
        std::vector<QuickExportImage> output;
        output.reserve(targets.size());
        std::size_t total_pixels = 0;
        for (const auto& target : targets) {
            if (target.label.empty() || target.layer_ids.empty() ||
                document.layers.size() >= settings.maximum_pixels ||
                target.layer_ids.size() >= settings.maximum_pixels - document.layers.size())
                return std::unexpected("Select a named layer or group within the export budget");
            const auto copies = document.layers.size() + target.layer_ids.size() + 1;
            const auto tile_pixels = settings.maximum_pixels / copies;
            if (!tile_pixels) return std::unexpected("The layer render exceeds the export budget");
            const int step = static_cast<int>(std::min<std::size_t>(512,
                std::max<std::size_t>(1, static_cast<std::size_t>(std::sqrt(static_cast<long double>(tile_pixels))))));
            std::optional<CanvasRegion> bounds;
            auto scanned = visit_tiles(view, step, [&](CanvasRegion tile) -> std::expected<void, std::string> {
                auto raster = render_selected(document, frame, target, tile, settings.maximum_pixels);
                if (!raster) return std::unexpected(raster.error());
                auto found = TransparentBoundsScanner{}(*raster, tile.origin, 0, settings.maximum_pixels);
                if (!found.ok()) return std::unexpected(found.error);
                if (found.bounds) bounds = bounds ? unite(*bounds, *found.bounds) : *found.bounds;
                return {};
            });
            if (!scanned) return std::unexpected(scanned.error());
            if (!bounds) return std::unexpected("The selected layer has no visible pixels");
            const auto count = std::uint64_t(bounds->extent.width) * std::uint64_t(bounds->extent.height);
            if (count > settings.maximum_pixels - total_pixels)
                return std::unexpected("Selected images exceed the export budget");
            total_pixels += static_cast<std::size_t>(count);
            RasterLayer image = makeRasterLayer(bounds->extent.width, bounds->extent.height, 0);
            auto rendered = visit_tiles(*bounds, step, [&](CanvasRegion tile) -> std::expected<void, std::string> {
                auto pixels = render_selected(document, frame, target, tile, settings.maximum_pixels);
                if (!pixels) return std::unexpected(pixels.error());
                const auto left = std::size_t(std::int64_t(tile.origin.x) - bounds->origin.x);
                const auto top = std::size_t(std::int64_t(tile.origin.y) - bounds->origin.y);
                for (int row = 0; row < tile.extent.height; ++row)
                    std::copy_n(pixels->pixels.begin() + std::size_t(row) * tile.extent.width,
                                tile.extent.width,
                                image.pixels.begin() + (top + std::size_t(row)) * image.width + left);
                return {};
            });
            if (!rendered) return std::unexpected(rendered.error());
            if (document.pixelAspectRatio.numerator != document.pixelAspectRatio.denominator) {
                Document isolated;
                isolated.extent = bounds->extent;
                isolated.pixelAspectRatio = document.pixelAspectRatio;
                isolated.assets.emplace_back(RasterAsset{"quick-export-pixels", std::move(image)});
                isolated.layers.emplace_back(StaticBitmapLayer{{"quick-export-layer", "Quick export"},
                                                               StaticSource{"quick-export-pixels"}});
                auto display = renderDisplayFrame(isolated, 0, RasterSampling::Smooth, settings.maximum_pixels);
                if (!display.ok()) return std::unexpected(display.message.empty() ? "Cannot apply pixel aspect ratio" : display.message);
                image = std::move(display.pixels);
            }
            BitmapExportOptions options;
            options.format = "jpeg";
            options.quality = settings.quality;
            options.matteArgb = settings.matte_argb;
            options.limits.maxPixelsPerFrame = settings.maximum_pixels;
            auto encoded = encodeBitmap(image, options);
            if (!encoded.ok()) return std::unexpected(encoded.result.message.empty() ? "Cannot encode JPEG" : encoded.result.message);
            auto warnings = std::move(encoded.result.warnings);
            warnings.emplace_back("JPEG transparency is composited against the opaque matte");
            warnings.emplace_back("Color profile and document metadata are not embedded by this export");
            output.push_back({target.label, *bounds, std::move(encoded.bytes), std::move(warnings)});
        }
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for quick export");
    } catch (const std::exception& exception) {
        return std::unexpected(exception.what());
    }
}

} // namespace congregation::native

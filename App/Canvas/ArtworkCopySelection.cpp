#include "Artwork.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// Render a detached image of the active layer without accessing a clipboard or
// publishing an edit. The caller owns the result and serializes document access.
std::optional<SelectionClipboardPixels> Artwork::copy_selected_pixels(FrameIndex frame)
{
    if (!file_.isOpen()) { fail("The working file is unavailable"); return {}; }
    if (stroke_active()) { fail("Finish the current stroke before copying"); return {}; }
    if (selected_nodes_include_group()) { fail("Select an individual layer before copying pixels");return {}; }
    if (frame >= draft_.timeline.frameCount) { fail("The current frame is outside the document timeline"); return {}; }
    if (layer_mask_selected()) return copy_selected_mask_pixels(frame);
    const auto selected = std::find_if(draft_.layers.begin(), draft_.layers.end(),
        [&](const auto& layer) { return layerProperties(layer).id == selected_; });
    if (selected == draft_.layers.end()) { fail("Select a layer to copy"); return {}; }
    const auto canvas = active_canvas_region();
    if (canvas.extent.width <= 0 || canvas.extent.height <= 0) { fail("The canvas is invalid"); return {}; }
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled))) {
        fail("Selection no longer matches the canvas"); return {};
    }
    auto region = selection_ ? selection_bounds() : std::optional<CanvasRegion>{canvas};
    if (!region) { fail("The selection contains no pixels"); return {}; }
    const auto left = std::max<std::int64_t>(region->origin.x, canvas.origin.x);
    const auto top = std::max<std::int64_t>(region->origin.y, canvas.origin.y);
    const auto right = std::min(std::int64_t(region->origin.x) + region->extent.width,
                                std::int64_t(canvas.origin.x) + canvas.extent.width);
    const auto bottom = std::min(std::int64_t(region->origin.y) + region->extent.height,
                                 std::int64_t(canvas.origin.y) + canvas.extent.height);
    if (right <= left || bottom <= top || right - left > std::numeric_limits<int>::max() ||
        bottom - top > std::numeric_limits<int>::max()) {
        fail("The selection is outside the active canvas"); return {};
    }
    const CanvasRegion clipped{{int(left), int(top)}, {int(right - left), int(bottom - top)}};
    const auto count = std::uint64_t(clipped.extent.width) * std::uint64_t(clipped.extent.height);
    if (count > 64ULL * 1024 * 1024 || count > history_budget_ / 16) {
        fail("The copied image exceeds the working budget"); return {};
    }
    try {
        const auto index = std::size_t(std::distance(draft_.layers.begin(), selected));
        auto rendered = renderFrameLayerTiles(draft_, frame, index, {{clipped, clipped.extent}});
        if (!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size() != 1) {
            fail(rendered.message.empty() ? "Cannot render the selected layer" : rendered.message); return {};
        }
        auto pixels = std::move(rendered.tiles.front().pixels);
        if (pixels.width != clipped.extent.width || pixels.height != clipped.extent.height ||
            pixels.pixels.size() != count) { fail("Invalid selected-layer rendering"); return {}; }
        if (selection_) for (int y = 0; y < pixels.height; ++y) for (int x = 0; x < pixels.width; ++x) {
            auto& pixel = pixels.pixels[std::size_t(y) * pixels.width + x];
            const auto coverage = unsigned(selection_coverage(double(clipped.origin.x) + x + .5,
                                                               double(clipped.origin.y) + y + .5));
            const auto alpha = ((pixel >> 24) * coverage + 127) / 255;
            pixel = (pixel & 0x00ffffffU) | (alpha << 24);
        }
        error_.clear();
        return SelectionClipboardPixels{std::move(pixels), clipped.origin};
    } catch (const std::bad_alloc&) { fail("Insufficient memory to copy the selected pixels"); return {}; }
}
} // namespace congregation::native

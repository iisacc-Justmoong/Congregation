#include "Artwork.h"
#include "PatternTiling.h"
#include <cstdint>
#include <utility>

namespace congregation::native {
bool Artwork::apply_pattern(const ::RasterLayer& tile, iiSharedCanvas::FrameIndex frame,
                            std::size_t maximum_samples) {
    using namespace iiSharedCanvas;
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    if (stroke_active()) return fail("Finish the current stroke before applying a pattern");
    if (frame >= draft_.timeline.frameCount) return fail("The pattern frame is out of range");
    const auto dense = selection_mask_handle();
    const auto tiled = tiled_selection_handle();
    if (!dense && !tiled && draft_.canvasMode != CanvasMode::Finite)
        return fail("Select an area before applying a pattern to an infinite canvas");
    const auto active = active_canvas_region();
    // Selection masks use the document's coordinates and extent, whereas an
    // unselected fill and the repeat phase belong to the active canvas.
    const auto domain = dense || tiled ? canvasRegion(draft_) : active;
    auto result = tile_pattern({tile, domain, dense.get(), tiled.get(), maximum_samples, active.origin});
    if (!result) return fail(result.error());
    const auto& region = result->region;
    if (region.origin.x < active.origin.x || region.origin.y < active.origin.y ||
        std::int64_t(region.origin.x) + region.extent.width > std::int64_t(active.origin.x) + active.extent.width ||
        std::int64_t(region.origin.y) + region.extent.height > std::int64_t(active.origin.y) + active.extent.height)
        return fail("The selection extends outside the active canvas");
    // The existing insertion path owns publication, layer identity and a
    // compact undo record. It is the only operation that mutates the document.
    return insert_raster_result(std::move(result->pixels), "Pattern", result->region.origin,
                                frame, RasterBlendMode::SourceOver);
}
} // namespace congregation::native

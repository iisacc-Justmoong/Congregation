#include "Artwork.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <utility>

namespace congregation::native {
bool Artwork::feather_selection(double radius)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (!std::isfinite(radius) || radius < 0 || radius > 256) return fail("Invalid feather radius");
    if (!selection_) return fail("Make a pixel selection before feathering");
    if (radius == 0) { error_.clear(); return true; }
    try {
        if (selection_->tiled) {
            auto result = selection_->tiled->feathered(radius);
            if (!result) return fail(result.error);
            return combine_tiled_selection(std::move(*result), iiSharedCanvas::MaskOperation::Replace);
        }
        if (!selection_->dense) return fail("The pixel selection is unavailable");
        // The SDK's dense filter temporarily holds three RGBA buffers and an
        // alpha mask. Bound its peak work to the caller's existing budget
        // before allocation; history admission is checked by the publisher.
        constexpr std::size_t bytes_per_sample = 3 * sizeof(std::uint32_t) + sizeof(std::uint8_t);
        if (selection_->dense->alpha.size() > history_budget_ / bytes_per_sample)
            return fail("Selection exceeds the feather work budget");
        auto result = iiSharedCanvas::featherMask(*selection_->dense, radius);
        if (!result.ok()) return fail(result.error);
        return change_selection(std::make_shared<iiSharedCanvas::RasterMask>(std::move(result.mask)));
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to feather the selection");
    }
}
} // namespace congregation::native

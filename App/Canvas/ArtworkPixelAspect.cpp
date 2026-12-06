#include "Artwork.h"

#include <new>

namespace congregation::native {
// The working document and its history are exclusively owned by Artwork.
// Prepare the value locally, then publish through the existing edit boundary;
// commit performs validation, conflict detection, notifications and rollback.
bool Artwork::set_pixel_aspect_ratio(iiSharedCanvas::DocumentPixelAspectRatio ratio)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing pixel aspect ratio");
    if (ratio.numerator == 0 || ratio.denominator == 0) return fail("Pixel aspect ratio must be positive");
    if (draft_.pixelAspectRatio == ratio) { error_.clear(); return true; }
    try {
        cancel();
        const auto selection = selected_;
        draft_.pixelAspectRatio = ratio;
        return commit(selection, std::nullopt, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to change pixel aspect ratio");
    }
}
} // namespace congregation::native

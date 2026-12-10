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

#if CONGREGATION_LAYER_SLICE_API
// Calibration is document metadata, independent of print resolution and the
// view transform. Artwork owns the draft; the caller retains no borrowed data.
bool Artwork::set_measurement_scale(std::optional<iiSharedCanvas::DocumentMeasurementScale> scale)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing measurement scale");
    if (scale && !iiSharedCanvas::validMeasurementScale(*scale)) return fail("Invalid measurement scale");
    if (draft_.measurementScale==scale) { error_.clear();return true; }
    try {
        cancel();
        const auto selection=selected_;
        draft_.measurementScale=std::move(scale);
        // Legacy drafts need the new header version before commit validation.
        draft_.formatVersion.minor=iiSharedCanvas::CurrentFormatMinor;
        return commit(selection,std::nullopt,{DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to change measurement scale");
    }
}
#endif
} // namespace congregation::native

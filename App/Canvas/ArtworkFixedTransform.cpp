#include "Artwork.h"
#include "LayerFixedTransform.h"

#include <new>

namespace congregation::native {
// The owner thread holds exclusive document access. Planning reads an immutable
// view; the existing edit transaction publishes every layer or restores all of
// them on failure. Pixel-selection and mask targets are rejected until their
// own content transformations can be represented without touching the layer.
bool Artwork::transform_fixed_layers(FixedLayerTransform operation, iiSharedCanvas::FrameIndex frame)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before transforming layers");
    if (has_selection()) return fail("Transforming selected pixels is not yet supported");
    if (layer_mask_selected()) return fail("Transforming an active layer mask is not yet supported");
    try {
        const auto selected = linked_transform_layers();
        auto plan = plan_fixed_layer_transform(draft_, selected, frame, operation, 64ULL * 1024 * 1024);
        if (!plan) return fail(plan.error());
        return edit([&](iiSharedCanvas::DocumentEditor& editor) {
            for (const auto& change : plan->changes)
                if (!editor.setLayerTransform(change.layer, change.transform).ok()) return false;
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to transform layers");
    }
}
} // namespace congregation::native

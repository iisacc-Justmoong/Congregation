#include "Artwork.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::layout_selected_layers(LayerLayoutCommand command, FrameIndex frame)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before arranging layers");
    if (layer_mask_selected()) return fail("Select layer content before arranging layers");
    try {
        const auto ids = selected_layers();
        const auto reference = has_selection() ? selection_bounds() : std::nullopt;
        if (has_selection() && !reference) return fail("The selection boundary is unavailable");
        auto offsets = plan_layer_layout(draft_, ids, frame, reference, command, 64ULL * 1024 * 1024);
        if (!offsets) return fail(offsets.error());
        if (std::ranges::all_of(*offsets, [](const auto& offset) {
                return offset.x == 0 && offset.y == 0;
            })) {
            error_.clear(); return true;
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& offset : *offsets) {
                if (offset.x == 0 && offset.y == 0) continue;
                const auto* item = findLayer(draft_, offset.id);
                if (!item) return false;
                auto transform = layerProperties(*item).transform;
                transform.translationX += offset.x;
                transform.translationY += offset.y;
                if (!std::isfinite(transform.translationX) || !std::isfinite(transform.translationY) ||
                    !editor.setLayerTransform(offset.id, transform).ok()) return false;
            }
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to arrange layers");
    }
}
} // namespace congregation::native

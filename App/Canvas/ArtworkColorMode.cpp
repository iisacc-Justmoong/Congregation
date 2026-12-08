#include "Artwork.h"
#include "ColorModeConversion.h"
#include <Validation/Validation.h>
#include <new>
#include <utility>

namespace congregation::native {
bool Artwork::apply_color_mode_plan(ColorModeConversionPlan plan)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current interaction before changing color mode");
    if (draft_.authorship.revision()!=plan.sourceRevision)
        return fail("The document changed while the color conversion was prepared");
    try {
        if (plan.flattened) {
            if (plan.flattenedLayer.empty() || !iiSharedCanvas::validate(*plan.flattened).ok() ||
                plan.flattened->authorship.revision()!=plan.sourceRevision ||
                !iiSharedCanvas::findLayer(*plan.flattened,plan.flattenedLayer))
                return fail("The prepared multichannel document is invalid");
            const auto before=selected_;
            draft_=std::move(*plan.flattened);selected_=std::move(plan.flattenedLayer);
            return commit(before,std::nullopt,{DocumentChangeKind::structure});
        }
        return edit([&](iiSharedCanvas::DocumentEditor& editor) {
            return editor.replaceColorRasters(std::move(plan.encoding),std::move(plan.rasters),plan.sourceRevision).ok();
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft(); (void)bind();
        return fail("Insufficient memory to publish the color conversion");
    }
}
} // namespace congregation::native

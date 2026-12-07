#include "Artwork.h"
#include "LayerSlicePlan.h"
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::new_layer_based_slice(std::string slice_id,const LayerSliceBudgets& budget)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected() || selected_nodes_include_group())
        return fail("Select an individual layer before creating a slice");
    const auto selected=selected_layers();
    if (selected.size()!=1 || selected.front()!=selected_)
        return fail("Select exactly one visual layer before creating a slice");
    try {
        auto relations=plan_new_layer_slice(draft_,selected_,std::move(slice_id),budget);
        if (!relations) return fail(relations.error());
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(*relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to create a layer slice");
    }
}

bool Artwork::clear_layer_slices()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current interaction before clearing slices");
    if (draft_.relations.slices.empty()) { error_.clear(); return true; }
    try {
        auto relations=plan_clear_layer_slices(draft_);
        if (!relations) return fail(relations.error());
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(*relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to clear layer slices");
    }
}
} // namespace congregation::native

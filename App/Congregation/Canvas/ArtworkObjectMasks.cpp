#include "Artwork.h"
#include <algorithm>
#include <new>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::apply_object_mask_groups(std::string_view expected_layer,std::uint64_t expected_revision,
    std::uint64_t expected_history_generation,SelectionLayerRelations relations,std::size_t maximum_objects)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before creating object masks");
    if (revision()!=expected_revision || history_generation()!=expected_history_generation || expected_layer.empty() ||
        selected_!=expected_layer || !findLayer(draft_,std::string(expected_layer)) || !maximum_objects)
        return fail("The document or selected layer changed before object masks were ready");
    const auto selected=selected_layers();
    if (selected.size()!=1 || selected.front()!=expected_layer ||
        hasLayerLock(draft_.relations.locks.effective(draft_,expected_layer),LayerLock::Structure))
        return fail("Select one unlocked layer before creating object masks");
    try {
        const auto& before=draft_.relations;
        const auto& old_groups=before.groups.groups(); const auto& new_groups=relations.groups.groups();
        if (relations.selections!=before.selections || relations.links!=before.links || relations.locks!=before.locks ||
#if CONGREGATION_LAYER_SLICE_API
            relations.slices!=before.slices || relations.guides!=before.guides ||
#endif
            relations.groups.memberships()!=before.groups.memberships() || new_groups.size()<old_groups.size() ||
            new_groups.size()-old_groups.size()>maximum_objects ||
            !std::equal(old_groups.begin(),old_groups.end(),new_groups.begin()))
            return fail("The object-mask result contains unrelated document changes");
        const auto parent=before.groups.groupOf(expected_layer);
        for (std::size_t i=old_groups.size();i<new_groups.size();++i) {
            const auto& group=new_groups[i];
            if (group.parentId!=parent || group.emptyAboveLayerId!=expected_layer || !group.mask ||
                !group.mask->coverage || !*group.mask->coverage || !group.visible ||
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
                group.vectorMask ||
#endif
                group.mode!=LayerGroupMode::PassThrough)
                return fail("The object-mask result contains an invalid group");
        }
        if (const auto error=relations.validate(draft_); !error.empty()) return fail(error);
        if (new_groups.size()==old_groups.size()) {error_.clear();return true;}
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to create object masks");
    }
}
} // namespace congregation::native

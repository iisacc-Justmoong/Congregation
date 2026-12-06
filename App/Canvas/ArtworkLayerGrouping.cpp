#include "Artwork.h"
#include "LayerGrouping.h"
#include <algorithm>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::group_selected_layers(std::string group_id, std::string name)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before grouping layers");
    if (layer_mask_selected()) return fail("Select layer content before grouping layers");
    try {
        const auto ids=selected_layers();
        auto plan=plan_layer_group(draft_,ids,std::move(group_id),std::move(name));
        if (!plan) return fail(plan.error());
        // Move only selected direct siblings. Moving them from top to bottom
        // keeps every unselected nested group intact at every intermediate step.
        std::vector<std::string> ordered;
        for (const auto& layer:draft_.layers) {
            const auto& id=layerProperties(layer).id;
            if (std::ranges::find(ids,id)!=ids.end()) ordered.push_back(id);
        }
        return edit([&](DocumentEditor& editor) {
            for (std::size_t i=ordered.size(); i>1; --i) {
                const auto& id=ordered[i-2]; const auto& above=ordered[i-1];
                const auto from=layerIndex(draft_,id), next=layerIndex(draft_,above);
                if (!from || !next || *from>=*next) return false;
                if (*from+1<*next && !editor.moveLayer(id,*next-1).ok()) return false;
            }
            for (std::size_t i=0;i<plan->order.size();++i)
                if (layerProperties(draft_.layers[i]).id!=plan->order[i]) return false;
            return editor.setSelectionLayerRelations(std::move(plan->relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to group layers");
    }
}

bool Artwork::ungroup_layer(std::string group_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before ungrouping layers");
    if (layer_mask_selected()) return fail("Select layer content before ungrouping layers");
    try {
        auto plan=plan_layer_ungroup(draft_,group_id);
        if (!plan) return fail(plan.error());
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(plan->relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to ungroup layers");
    }
}

bool Artwork::move_layer_into_group(std::string layer_id, std::string group_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before moving a layer");
    if (layer_mask_selected()) return fail("Select layer content before moving it");
    try {
        auto relations=plan_layer_into_group(draft_,layer_id,group_id);
        if (!relations) return fail(relations.error());
        if (*relations==draft_.relations) { error_.clear(); return true; }
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(*relations)).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to move the layer");
    }
}
bool Artwork::set_group_visible(std::string group_id, bool visible)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing group visibility");
    const auto* group = draft_.relations.groups.find(group_id);
    if (!group) return fail("The layer group is unavailable");
    if (group->visible == visible) { error_.clear(); return true; }
    try {
        auto relations = draft_.relations;
        if (!relations.groups.setVisible(group_id, visible)) return fail("Cannot change group visibility");
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        }, {DocumentChangeKind::properties, std::move(group_id)});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to change group visibility");
    }
}
} // namespace congregation::native

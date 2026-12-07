#include "Artwork.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::layout_selected_layers(LayerLayoutCommand command, FrameIndex frame)
{
    return layout_selected_layers(command,frame,{});
}

bool Artwork::layout_selected_layers(LayerLayoutCommand command, FrameIndex frame, std::string_view group_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before arranging layers");
    if (layer_mask_selected()) return fail("Select layer content before arranging layers");
    try {
        auto nodes=selected_layer_nodes();
        if (!group_id.empty()) {
            const auto& tree=draft_.relations.groups;
            if (!tree.find(group_id)) return fail("The selected group no longer exists");
            std::vector<std::string> descendants;
            for (const auto& layer:draft_.layers) {
                const auto& id=layerProperties(layer).id;
                if (tree.descendsFrom(tree.groupOf(id),group_id)) descendants.push_back(id);
            }
            if (descendants!=selected_layers()) return fail("The group selection changed");
            nodes={std::string(group_id)};
        }
        const auto reference = has_selection() ? selection_bounds() : std::nullopt;
        if (has_selection() && !reference) return fail("The selection boundary is unavailable");
        auto plan=plan_node_layout(draft_,nodes,frame,reference,command,64ULL * 1024 * 1024);
        if (!plan) return fail(plan.error());
        const auto unchanged=[](const auto& offset) {
                return offset.x == 0 && offset.y == 0;
            };
        if (std::ranges::all_of(plan->layers,unchanged) && std::ranges::all_of(plan->groups,unchanged)) {
            error_.clear(); return true;
        }
        auto relations=draft_.relations;
        bool masksChanged=false;
        for (const auto& offset:plan->groups) {
            if (unchanged(offset)) continue;
            const auto* group=relations.groups.find(offset.id);
            if (!group) return fail("A linked group no longer exists");
            if (hasLayerLock(draft_.relations.locks.effectiveGroup(draft_,offset.id),LayerLock::Transform))
                return fail("A linked group is locked");
            if (group->mask) {
                auto mask=*group->mask;
                mask.transform.translationX+=offset.x;mask.transform.translationY+=offset.y;
                if (!valid_layer_affine(mask.transform) || !relations.groups.setMask(offset.id,std::move(mask)))
                    return fail("The resulting group mask transform is invalid");
                masksChanged=true;
            }
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            if (group->vectorMask) {
                auto mask=*group->vectorMask;
                mask.transform.translationX+=offset.x;mask.transform.translationY+=offset.y;
                if (!valid_layer_affine(mask.transform) || !relations.groups.setVectorMask(offset.id,std::move(mask)))
                    return fail("The resulting group vector mask transform is invalid");
                masksChanged=true;
            }
#endif
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& offset : plan->layers) {
                if (unchanged(offset)) continue;
                const auto* item = findLayer(draft_, offset.id);
                if (!item) return false;
                auto transform = layerProperties(*item).transform;
                double dx=offset.x,dy=offset.y;
                if (const auto& boardId=layerProperties(*item).artboardId;boardId) {
                    const auto* board=findArtboard(draft_,*boardId);
                    if (!board) return false;
                    if (board->geometry) {
                        const auto& t=board->geometry->transform;
                        const auto det=t.m11*t.m22-t.m12*t.m21;
                        if (!std::isfinite(det) || det==0) return false;
                        dx=(t.m22*offset.x-t.m21*offset.y)/det;
                        dy=(-t.m12*offset.x+t.m11*offset.y)/det;
                    }
                }
                transform.translationX += dx;
                transform.translationY += dy;
                if (!std::isfinite(transform.translationX) || !std::isfinite(transform.translationY) ||
                    !editor.setLayerTransform(offset.id, transform).ok()) return false;
            }
            if (masksChanged && !editor.setSelectionLayerRelations(std::move(relations)).ok()) return false;
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to arrange layers");
    }
}
} // namespace congregation::native

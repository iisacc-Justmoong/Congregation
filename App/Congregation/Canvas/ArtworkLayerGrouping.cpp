#include "Artwork.h"
#include "LayerGrouping.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::group_selected_layers(std::string group_id, std::string name)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before grouping layers");
    if (layer_mask_selected()) return fail("Select layer content before grouping layers");
    try {
        const auto ids=selected_layer_nodes();
        auto plan=plan_layer_nodes_group(draft_,ids,std::move(group_id),std::move(name));
        if (!plan) return fail(plan.error());
        // Whole-group moves cannot pass through partially reordered states:
        // prepare detached layers, then install order and tree together.
        std::vector<Layer> ordered;ordered.reserve(plan->order.size());
        for (const auto& id:plan->order) {
            const auto* layer=findLayer(draft_,id);
            if (!layer) return fail("A planned layer is unavailable");
            ordered.push_back(*layer);
        }
        const auto before=selected_;
        draft_.layers=std::move(ordered);
        draft_.relations=std::move(plan->relations);
        draft_.formatVersion.minor=CurrentFormatMinor;
        if (!validate(draft_).ok()) {
            restore_draft();bind();return fail("The grouped document is invalid");
        }
        return commit(before,std::nullopt,{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to group layers");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
    }
}

bool Artwork::ungroup_layer(std::string group_id,bool discard_group_properties,bool preserve_clipping)
{
    const std::array groups{std::move(group_id)};
    return ungroup_layers(groups,discard_group_properties,preserve_clipping);
}

bool Artwork::ungroup_layers(std::span<const std::string> group_ids,bool discard_group_properties,bool preserve_clipping)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before ungrouping layers");
    if (layer_mask_selected()) return fail("Select layer content before ungrouping layers");
    if (group_ids.empty()) return fail("Select one or more groups");
    const auto before_selection=selected_;
    const auto rollback=[&](std::string message) {
        restore_draft();selected_=before_selection;bind();return fail(std::move(message));
    };
    try {
        std::vector<std::string> ordered(group_ids.begin(),group_ids.end());
        std::unordered_set<std::string_view> distinct;
        for (const auto& id:ordered)
            if (id.empty() || !distinct.insert(id).second || !draft_.relations.groups.find(id))
                return fail("Selected groups must be present and distinct");
        const auto depth=[&](std::string_view id) {
            std::size_t count=0;
            while (count<=draft_.relations.groups.groups().size()) {
                const auto* group=draft_.relations.groups.find(id);
                if (!group) break;
                ++count;id=group->parentId;
            }
            return count;
        };
        std::stable_sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b){return depth(a)>depth(b);});
        for (const auto& group_id:ordered) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        std::string group_vector_asset;
        if (const auto* group=draft_.relations.groups.find(group_id);group && group->vectorMask)
            group_vector_asset=group->vectorMask->assetId;
        const auto remove_orphan=[&](DocumentEditor& editor) {
            return group_vector_asset.empty() || !findAsset(draft_,group_vector_asset) ||
                !assetReferences(draft_,group_vector_asset).empty() || editor.removeAsset(group_vector_asset).ok();
        };
#endif
        auto plan=plan_layer_node_ungroup(draft_,group_id,false,preserve_clipping);
        if (!plan && discard_group_properties)
            plan=plan_layer_node_ungroup(draft_,group_id,true,preserve_clipping);
        if (!plan) return rollback(plan.error());
        if (plan->transferred_mask) {
            const auto& [layer_id,source]=*plan->transferred_mask;
            const auto* layer=findLayer(draft_,layer_id);
            if (!layer || !source.coverage) return rollback("The group mask is unavailable");
            const auto domain=source.coverage->domain();
            if (domain.extent.width<=0 || domain.extent.height<=0 ||
                std::uint64_t(domain.extent.width)*domain.extent.height>std::min<std::uint64_t>(64ULL*1024*1024,history_budget_/8))
                return rollback("The group mask exceeds the ungroup history budget");
            auto coverage=source.coverage->materialize(domain);
            if (!coverage) return rollback(coverage.error());
            auto pixels=makeRasterLayer(domain.extent.width,domain.extent.height,0);
            for (std::size_t i=0;i<pixels.pixels.size();++i)
                pixels.pixels[i]=(std::uint32_t(coverage->alpha[i])<<24)|0x00ffffffU;
            std::string asset;
            for (std::size_t n=1;n<=65536;++n) {
                auto candidate="ungroup-mask-"+std::to_string(revision())+"-"+std::to_string(n);
                if (!findAsset(draft_,candidate) && !findAudioAsset(draft_,candidate)) {asset=std::move(candidate);break;}
            }
            if (asset.empty()) return rollback("Group mask identities are exhausted");
            LayerMask mask;mask.assetId=asset;mask.enabled=source.enabled;mask.inverted=source.inverted;
            mask.density=source.density;mask.channel=MaskChannel::Alpha;mask.outsideCoverage=0;mask.linkedToLayer=false;
            // The generated raster starts at zero, while the original sparse
            // coverage starts at its domain origin. Retain the group's full
            // coverage-to-document transform when transferring ownership.
            const auto& sourceTransform=source.transform;
            mask.transform=sourceTransform;
            mask.transform.translationX+=sourceTransform.m11*domain.origin.x+sourceTransform.m21*domain.origin.y;
            mask.transform.translationY+=sourceTransform.m12*domain.origin.x+sourceTransform.m22*domain.origin.y;
            const auto& properties=layerProperties(*layer);
            if (properties.artboardId) {
                const auto* board=findArtboard(draft_,*properties.artboardId);
                if (!board) return rollback("The group's artboard is unavailable");
                if (!board->geometry) {
                    mask.transform.translationX-=board->region.origin.x;
                    mask.transform.translationY-=board->region.origin.y;
                } else {
                    const auto& t=board->geometry->transform;
                    const auto determinant=t.m11*t.m22-t.m12*t.m21;
                    if (!std::isfinite(determinant) || determinant==0) return rollback("The artboard transform is not invertible");
                    const auto original=mask.transform;
                    const auto x=original.translationX-t.translationX,y=original.translationY-t.translationY;
                    mask.transform={(t.m22*original.m11-t.m21*original.m12)/determinant,
                                    (-t.m12*original.m11+t.m11*original.m12)/determinant,
                                    (t.m22*original.m21-t.m21*original.m22)/determinant,
                                    (-t.m12*original.m21+t.m11*original.m22)/determinant,
                                    (t.m22*x-t.m21*y)/determinant,(-t.m12*x+t.m11*y)/determinant};
                }
            }
            auto appearance=properties.appearance;
            if (!appearance.rasterMask) appearance.rasterMask=std::move(mask);
            else {
                std::string entry_id;
                for (std::size_t n=1;n<=65536;++n) {
                    auto candidate="ungrouped-mask-"+std::to_string(n);
                    if (std::ranges::none_of(appearance.maskStack,[&](const auto& entry){return entry.id==candidate;})) {
                        entry_id=std::move(candidate);break;
                    }
                }
                if (entry_id.empty()) return rollback("Layer mask identities are exhausted");
                appearance.maskStack.push_back({std::move(entry_id),"Group Mask",std::move(mask),MaskCombineMode::Intersect});
            }
            DocumentEditor editor(draft_);
            for (const auto& id:plan->hidden_layers)
                if (!editor.setLayerVisible(id,false).ok()) return rollback(editor.lastResult().message);
            if (!editor.insertRasterAsset(asset,std::move(pixels)).ok() ||
                !editor.setLayerAppearance(layer_id,std::move(appearance)).ok() ||
                !editor.setSelectionLayerRelations(std::move(plan->relations)).ok())
                return rollback(editor.lastResult().message);
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            if (!remove_orphan(editor)) return rollback(editor.lastResult().message);
#endif
            continue;
        }
        DocumentEditor editor(draft_);
        for (const auto& id:plan->hidden_layers)
            if (!editor.setLayerVisible(id,false).ok()) return rollback(editor.lastResult().message);
        if (!editor.setSelectionLayerRelations(std::move(plan->relations)).ok())
            return rollback(editor.lastResult().message);
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        if (!remove_orphan(editor)) return rollback(editor.lastResult().message);
#endif
        }
        return commit(before_selection,std::nullopt,{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to ungroup layers");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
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

// Group masks live in document coordinates and are independent of the
// projected child-layer selection. The immutable selection is shared until
// the document transaction takes its own value. An inverted empty mask gives
// reveal-all coverage even beyond the finite mask domain.
bool Artwork::create_group_mask(const std::string& group_id, FrameIndex frame,
                                LayerMaskInitialization initialization)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before creating a mask");
    if (initialization!=LayerMaskInitialization::automatic &&
        initialization!=LayerMaskInitialization::reveal_all &&
        initialization!=LayerMaskInitialization::hide_all &&
        initialization!=LayerMaskInitialization::reveal_selection &&
        initialization!=LayerMaskInitialization::hide_selection)
        return fail("Invalid layer mask initialization");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group) return fail("The selected group is unavailable");
    if (group->mask) {
        if (initialization==LayerMaskInitialization::automatic) return select_layer_mask(group_id);
        return fail("The selected group already has a raster mask");
    }
    if (frame>=draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,group_id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected group is locked");
    const bool use_selection=initialization==LayerMaskInitialization::reveal_selection ||
        initialization==LayerMaskInitialization::hide_selection ||
        (initialization==LayerMaskInitialization::automatic && bool(selection_));
    if (use_selection && !selection_) return fail("Select pixels before creating a selection-based mask");
    if (use_selection && !selection_->dense && !selection_->tiled)
        return fail("The selection coverage is unavailable");
    try {
        const auto domain=canvasRegion(draft_);
        std::shared_ptr<const TiledMask> coverage;
        if (use_selection && selection_->tiled) {
            if (selection_->tiled->domain()!=domain) return fail("Selection no longer matches the canvas");
            coverage=selection_->tiled;
        } else {
            TiledMaskLimits limits;
            limits.maximumDenseBytes=std::min(limits.maximumDenseBytes,history_budget_);
            auto converted=use_selection && selection_->dense
                ? TiledMask::fromRaster(domain,canvasOrigin(draft_),*selection_->dense,0,limits)
                : TiledMask::fromSnapshot({domain,0,{}},limits);
            if (!converted) return fail(converted.error);
            coverage=std::make_shared<const TiledMask>(std::move(converted.mask));
        }
        if (!coverage || coverage->storage_bytes()>history_budget_)
            return fail("Group mask exceeds the working or undo budget");
        LayerGroupMask mask;
        mask.coverage=std::move(coverage);
        mask.inverted=initialization==LayerMaskInitialization::reveal_all ||
            initialization==LayerMaskInitialization::hide_selection ||
            (initialization==LayerMaskInitialization::automatic && !use_selection);
        auto relations=draft_.relations;auto mask_target=group_id;
        if (!relations.groups.setMask(group_id,std::move(mask))) return fail("Cannot create the group mask");
        if (!edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,group_id})) return false;
        group_mask_edit_group_.swap(mask_target);mask_edit_layer_.clear();notify_selection();return true;
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to create a group mask");
    }
}

// Toggling changes only the group's mask metadata. The child layers and the
// immutable coverage remain owned by the document and keep their identities.
bool Artwork::set_group_mask_enabled(const std::string& group_id,bool enabled)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing a mask");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || !group->mask) return fail("The selected group has no raster mask");
    if (group->mask->enabled==enabled) {error_.clear();return true;}
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,group_id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected group is locked");
    try {
        auto mask=*group->mask;mask.enabled=enabled;
        auto relations=draft_.relations;
        if (!relations.groups.setMask(group_id,std::move(mask))) return fail("Cannot change the group mask");
        return edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,group_id});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to change a group mask");
    }
}

// Removing the group reference does not modify any child mask or shared
// selection. Document history owns the prior coverage until it is discarded.
bool Artwork::remove_group_mask(const std::string& group_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before removing a mask");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || !group->mask) return fail("The selected group has no raster mask");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,group_id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected group is locked");
    try {
        auto relations=draft_.relations;
        if (!relations.groups.setMask(group_id,std::nullopt)) return fail("Cannot remove the group mask");
        if (!edit([&](DocumentEditor& editor) {
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,group_id})) return false;
        if (group_mask_edit_group_==group_id) {group_mask_edit_group_.clear();notify_selection();}
        return true;
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to remove a group mask");
    }
}
} // namespace congregation::native

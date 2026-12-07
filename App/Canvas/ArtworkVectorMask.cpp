#include "Artwork.h"

#include <new>
#include <cmath>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// The caller supplies the new identity; this owner-thread operation borrows
// the current document only until its existing transaction publishes the new
// vector asset and mask together. Locks, collisions and allocation failures
// leave the source, selection and history unchanged.
bool Artwork::create_vector_mask(VectorMaskInitialization initialization, std::string asset_id)
{
    if (selected_nodes_include_group()) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        const auto nodes=selected_layer_nodes();
        if (nodes.size()==1) return create_group_vector_mask(nodes.front(),initialization,std::move(asset_id));
#endif
        return fail("Select a single group for a vector mask");
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before creating a vector mask");
    if (initialization != VectorMaskInitialization::reveal_all &&
        initialization != VectorMaskInitialization::hide_all)
        return fail("Invalid vector mask initialization");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || layerRole(*layer) != LayerRole::Artwork)
        return fail("Select an artwork layer before creating a vector mask");
    const auto& properties = layerProperties(*layer);
    if (properties.appearance.vectorMask) return fail("The selected layer already has a vector mask");
    if (asset_id.empty() || findAsset(draft_, asset_id)) return fail("The vector mask asset ID is empty or already in use");
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        auto appearance = properties.appearance;
        LayerMask mask; mask.assetId = asset_id; mask.outsideCoverage = 0;
        mask.inverted = initialization == VectorMaskInitialization::reveal_all;
        appearance.vectorMask = std::move(mask);
        const auto key = selected_;
        // An empty vector has zero coverage inside and outside its viewport.
        // Inversion turns it into a whole-plane white mask without flattening.
        return edit([&](DocumentEditor& editor) {
            return editor.insertVectorAsset(asset_id, {1, 1}, {}).ok() &&
                   editor.setLayerAppearance(key, std::move(appearance)).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to create a vector mask");
    }
}

#if CONGREGATION_LAYER_SLICE_API
// The new mask owns a copy of the work path, so subsequent mask or path edits
// never mutate each other. Unlinked mask coordinates are converted from world
// space into the target artboard's coordinate system before publication.
bool Artwork::create_vector_mask_from_work_path(std::string asset_id)
{
    if (selected_nodes_include_group()) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        const auto nodes=selected_layer_nodes();
        if (nodes.size()==1) return create_group_vector_mask_from_work_path(nodes.front(),std::move(asset_id));
#endif
        return fail("Select a single group for a vector mask");
    }
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected() || selected_layers().size()!=1)
        return fail("Select one layer and finish the current interaction");
    const auto* layer=findLayer(draft_,selected_);
    if (!layer || layerRole(*layer)!=LayerRole::Artwork || layerProperties(*layer).appearance.vectorMask)
        return fail("Select an artwork layer without a vector mask");
    if (!draft_.workPathAssetId) return fail("There is no current work path");
    const auto* source=findVectorAsset(draft_,*draft_.workPathAssetId);
    if (!source || source->paths.empty() || asset_id.empty() || findAsset(draft_,asset_id))
        return fail("The work path or new mask identity is unavailable");
    const auto locks=draft_.relations.locks.effective(draft_,selected_);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        auto copy=*source;copy.id=asset_id;
        for (auto& path:copy.paths) {path.fill=SolidPaint{0xffffffffU};path.stroke.reset();}
        if (copy.shape) copy.shape->color=0xffffffffU;
        LayerMask mask;mask.assetId=asset_id;mask.channel=MaskChannel::Alpha;
        mask.outsideCoverage=0;mask.linkedToLayer=false;
        mask.transform=draft_.workPathTransform;
        mask.transform.translationX+=draft_.workPathOrigin.x;mask.transform.translationY+=draft_.workPathOrigin.y;
        const auto& properties=layerProperties(*layer);
        if (properties.artboardId) {
            const auto* board=findArtboard(draft_,*properties.artboardId);
            if (!board) return fail("The selected layer's artboard is unavailable");
            if (!board->geometry) {
                mask.transform.translationX-=board->region.origin.x;
                mask.transform.translationY-=board->region.origin.y;
            } else {
                const auto& t=board->geometry->transform;
                const auto determinant=t.m11*t.m22-t.m12*t.m21;
                if (!std::isfinite(determinant) || determinant==0) return fail("The artboard transform is not invertible");
                const auto world=mask.transform;
                const auto x=world.translationX-t.translationX,y=world.translationY-t.translationY;
                mask.transform={(t.m22*world.m11-t.m21*world.m12)/determinant,
                    (-t.m12*world.m11+t.m11*world.m12)/determinant,
                    (t.m22*world.m21-t.m21*world.m22)/determinant,
                    (-t.m12*world.m21+t.m11*world.m22)/determinant,
                    (t.m22*x-t.m21*y)/determinant,(-t.m12*x+t.m11*y)/determinant};
            }
        }
        auto appearance=properties.appearance;appearance.vectorMask=std::move(mask);
        const auto key=selected_;auto shape=std::move(copy.shape);
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertVectorAsset(asset_id,copy.viewport,std::move(copy.paths)).ok()) return false;
            auto* inserted=findVectorAsset(draft_,asset_id);if (!inserted) return false;
            inserted->shape=std::move(shape);
            return editor.setLayerAppearance(key,std::move(appearance)).ok();
        },{DocumentChangeKind::properties,key});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to copy the work path");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}
#endif

// Change only the mask's enabled bit. The stored vector and every other mask
// remain owned by the document; identical requests are history-free no-ops.
bool Artwork::set_vector_mask_enabled(bool enabled)
{
    if (selected_nodes_include_group()) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        const auto nodes=selected_layer_nodes();
        if (nodes.size()==1) return set_group_vector_mask_enabled(nodes.front(),enabled);
#endif
        return fail("Select a single group for a vector mask");
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing a vector mask");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || !layerProperties(*layer).appearance.vectorMask)
        return fail("The selected layer has no vector mask");
    const auto& properties = layerProperties(*layer);
    if (properties.appearance.vectorMask->enabled == enabled) { error_.clear(); return true; }
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        const auto key = selected_;
        auto appearance = properties.appearance;
        appearance.vectorMask->enabled = enabled;
        return edit([&](DocumentEditor& editor) {
            return editor.setLayerAppearance(key, std::move(appearance)).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to change a vector mask");
    }
}

// Remove the reference first, then remove the vector asset only if no layer,
// mask or other document reference still owns it. The enclosing edit makes
// the two changes atomic and restores them together through document history.
bool Artwork::remove_vector_mask()
{
    if (selected_nodes_include_group()) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        const auto nodes=selected_layer_nodes();
        if (nodes.size()==1) return remove_group_vector_mask(nodes.front());
#endif
        return fail("Select a single group for a vector mask");
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before removing a vector mask");
    const auto* layer = findLayer(draft_, selected_);
    if (!layer || !layerProperties(*layer).appearance.vectorMask)
        return fail("The selected layer has no vector mask");
    const auto& properties = layerProperties(*layer);
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    try {
        const auto key = selected_;
        auto appearance = properties.appearance;
        const auto asset = appearance.vectorMask->assetId;
        appearance.vectorMask.reset();
        return edit([&](DocumentEditor& editor) {
            if (!editor.setLayerAppearance(key, std::move(appearance)).ok()) return false;
            return !assetReferences(draft_, asset).empty() || editor.removeAsset(asset).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to remove a vector mask");
    }
}

#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
namespace {
// Group masks share ownership with document assets and obey every inherited
// mask-edit lock. The document and returned flags remain caller-owned.
bool group_vector_mask_locked(const Document& document,const std::string& group)
{
    const auto locks=document.relations.locks.effectiveGroup(document,group);
    return hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
           hasLayerLock(locks,LayerLock::Transparency);
}
}

bool Artwork::create_group_vector_mask(const std::string& group_id,VectorMaskInitialization initialization,
                                       std::string asset_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before creating a vector mask");
    if (initialization!=VectorMaskInitialization::reveal_all && initialization!=VectorMaskInitialization::hide_all)
        return fail("Invalid vector mask initialization");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || group->vectorMask) return fail("Select a group without a vector mask");
    if (asset_id.empty() || findAsset(draft_,asset_id) || findAudioAsset(draft_,asset_id))
        return fail("The vector mask asset ID is empty or already in use");
    if (group_vector_mask_locked(draft_,group_id)) return fail("The selected group is locked");
    try {
        LayerMask mask;mask.assetId=asset_id;mask.linkedToLayer=false;mask.outsideCoverage=0;
        mask.inverted=initialization==VectorMaskInitialization::reveal_all;
        auto relations=draft_.relations;
        if (!relations.groups.setVectorMask(group_id,std::move(mask))) return fail("Cannot create the group vector mask");
        return edit([&](DocumentEditor& editor) {
            return editor.insertVectorAsset(asset_id,{1,1},{}).ok() &&
                   editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,group_id});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to create a group vector mask");
    }
}

#if CONGREGATION_LAYER_SLICE_API
// The new vector asset is a detached copy of the work path. Its transform is
// already in document coordinates, including the work path origin.
bool Artwork::create_group_vector_mask_from_work_path(const std::string& group_id,std::string asset_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected() || group_mask_selected()) return fail("Finish the current interaction");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || group->vectorMask) return fail("Select a group without a vector mask");
    if (!draft_.workPathAssetId) return fail("There is no current work path");
    const auto* source=findVectorAsset(draft_,*draft_.workPathAssetId);
    if (!source || source->paths.empty() || asset_id.empty() || findAsset(draft_,asset_id) || findAudioAsset(draft_,asset_id))
        return fail("The work path or new mask identity is unavailable");
    if (group_vector_mask_locked(draft_,group_id)) return fail("The selected group is locked");
    try {
        auto copy=*source;
        for (auto& path:copy.paths) {path.fill=SolidPaint{0xffffffffU};path.stroke.reset();}
        if (copy.shape) copy.shape->color=0xffffffffU;
        LayerMask mask;mask.assetId=asset_id;mask.channel=MaskChannel::Alpha;
        mask.outsideCoverage=0;mask.linkedToLayer=false;mask.transform=draft_.workPathTransform;
        mask.transform.translationX+=draft_.workPathOrigin.x;mask.transform.translationY+=draft_.workPathOrigin.y;
        auto relations=draft_.relations;
        if (!relations.groups.setVectorMask(group_id,std::move(mask))) return fail("Cannot create the group vector mask");
        auto shape=std::move(copy.shape);
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertVectorAsset(asset_id,copy.viewport,std::move(copy.paths)).ok()) return false;
            auto* inserted=findVectorAsset(draft_,asset_id);if (!inserted) return false;
            inserted->shape=std::move(shape);
            return editor.setSelectionLayerRelations(std::move(relations)).ok();
        },{DocumentChangeKind::properties,group_id});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to copy the work path");
    } catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}
#endif

bool Artwork::set_group_vector_mask_enabled(const std::string& group_id,bool enabled)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing a vector mask");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || !group->vectorMask) return fail("The selected group has no vector mask");
    if (group->vectorMask->enabled==enabled) {error_.clear();return true;}
    if (group_vector_mask_locked(draft_,group_id)) return fail("The selected group is locked");
    try {
        auto mask=*group->vectorMask;mask.enabled=enabled;
        auto relations=draft_.relations;
        if (!relations.groups.setVectorMask(group_id,std::move(mask))) return fail("Cannot change the group vector mask");
        return edit([&](DocumentEditor& editor) {return editor.setSelectionLayerRelations(std::move(relations)).ok();},
                    {DocumentChangeKind::properties,group_id});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to change a group vector mask");
    }
}

// The asset is removed only after all other layer, group and work-path owners
// are gone; undo retains both the descriptor and its original vector data.
bool Artwork::remove_group_vector_mask(const std::string& group_id)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before removing a vector mask");
    const auto* group=draft_.relations.groups.find(group_id);
    if (!group || !group->vectorMask) return fail("The selected group has no vector mask");
    if (group_vector_mask_locked(draft_,group_id)) return fail("The selected group is locked");
    try {
        const auto asset=group->vectorMask->assetId;auto relations=draft_.relations;
        if (!relations.groups.setVectorMask(group_id,std::nullopt)) return fail("Cannot remove the group vector mask");
        return edit([&](DocumentEditor& editor) {
            if (!editor.setSelectionLayerRelations(std::move(relations)).ok()) return false;
            return !assetReferences(draft_,asset).empty() || editor.removeAsset(asset).ok();
        },{DocumentChangeKind::properties,group_id});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to remove a group vector mask");
    }
}
#endif
} // namespace congregation::native

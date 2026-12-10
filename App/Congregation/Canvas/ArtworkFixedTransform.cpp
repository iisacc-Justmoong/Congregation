#include "Artwork.h"
#include "LayerFixedTransform.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace congregation::native {
namespace {
// Compose owned affine values; neither input nor document state is changed.
AffineTransform compose(const AffineTransform& a,const AffineTransform& b)
{
    return {a.m11*b.m11+a.m21*b.m12,a.m12*b.m11+a.m22*b.m12,
        a.m11*b.m21+a.m21*b.m22,a.m12*b.m21+a.m22*b.m22,
        a.m11*b.translationX+a.m21*b.translationY+a.translationX,
        a.m12*b.translationX+a.m22*b.translationY+a.translationY};
}
std::optional<AffineTransform> inverse(const AffineTransform& t)
{
    const auto determinant=t.m11*t.m22-t.m12*t.m21;
    if (!std::isfinite(determinant) || determinant==0) return {};
    AffineTransform out{t.m22/determinant,-t.m12/determinant,-t.m21/determinant,t.m11/determinant,0,0};
    out.translationX=-(out.m11*t.translationX+out.m21*t.translationY);
    out.translationY=-(out.m12*t.translationX+out.m22*t.translationY);
    return valid_layer_affine(out) ? std::optional{out} : std::nullopt;
}
}
// Route the menu command according to the active editing target. Each target's
// transaction owns its own failure and undo behavior on the document thread.
bool Artwork::transform_fixed_active_target(FixedLayerTransform operation, iiSharedCanvas::FrameIndex frame,
                                            std::optional<std::uint32_t> maskBackground)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before transforming layers");
    if (has_selection()) {
        const auto nodes=selected_layer_nodes();
        if (std::ranges::any_of(nodes,[&](const auto& id){return draft_.relations.groups.find(id)!=nullptr;}))
            return fail("Select a single layer before transforming selected pixels");
        return transform_fixed_selected_pixels(operation,frame,maskBackground);
    }
    if (layer_mask_selected()) return transform_fixed_mask(operation,frame);
    if (group_mask_selected()) return transform_fixed_group_mask(operation,frame);
    return transform_fixed_layers(operation,frame);
}

// The owner thread holds exclusive document access. Planning reads an immutable
// view; the existing transaction publishes all whole layers or none of them.
bool Artwork::transform_fixed_layers(FixedLayerTransform operation, iiSharedCanvas::FrameIndex frame)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before transforming layers");
    if (has_selection() || layer_mask_selected() || group_mask_selected())
        return fail("A whole-layer transform requires layer content to be the active target");
    try {
        const auto groups=linked_transform_groups();
        for (const auto& id:groups) {
            const auto* group=draft_.relations.groups.find(id);
            if (!group) return fail("A linked group no longer exists");
            if (hasLayerLock(draft_.relations.locks.effectiveGroup(draft_,id),iiSharedCanvas::LayerLock::Transform))
                return fail("A linked group is locked");
        }
        const auto selected = linked_transform_layers();
        auto plan = plan_fixed_layer_transform(draft_, selected, frame, operation, 64ULL * 1024 * 1024);
        if (!plan) return fail(plan.error());
        auto relations=draft_.relations;
        bool masksChanged=false;
        for (const auto& id:groups) {
            const auto* group=relations.groups.find(id);
            if (!group) continue;
            if (group->mask) {
                auto mask=*group->mask;
                mask.transform=compose(plan->world,mask.transform);
                if (!valid_layer_affine(mask.transform) || !relations.groups.setMask(id,std::move(mask)))
                    return fail("The resulting group mask transform is invalid");
                masksChanged=true;
            }
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            if (group->vectorMask) {
                auto mask=*group->vectorMask;mask.transform=compose(plan->world,mask.transform);
                if (!valid_layer_affine(mask.transform) || !relations.groups.setVectorMask(id,std::move(mask)))
                    return fail("The resulting group vector mask transform is invalid");
                masksChanged=true;
            }
#endif
        }
        return edit([&](iiSharedCanvas::DocumentEditor& editor) {
            for (const auto& change : plan->changes)
                if (!editor.setLayerTransform(change.layer, change.transform).ok()) return false;
            if (masksChanged && !editor.setSelectionLayerRelations(std::move(relations)).ok()) return false;
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to transform layers");
    }
}

// Only the mask's retained transform is changed, leaving its parent layer and
// selection intact. All preparation precedes the single reversible edit.
bool Artwork::transform_fixed_mask(FixedLayerTransform operation, iiSharedCanvas::FrameIndex frame)
{
    try {
        using namespace iiSharedCanvas;
        if (frame>=draft_.timeline.frameCount) return fail("The frame is out of range");
        const auto* layer=findLayer(draft_,selected_);
        if (!layer || !layerProperties(*layer).appearance.rasterMask) return fail("The selected mask is unavailable");
        auto appearance=layerProperties(*layer).appearance;
        auto& mask=*appearance.rasterMask;
        const auto* asset=findRasterAsset(draft_,mask.assetId);
        if (!asset || asset->pixels.width<=0 || asset->pixels.height<=0) return fail("The mask raster is unavailable");
        const auto locks=draft_.relations.locks.effective(draft_,selected_);
        if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels))
            return fail("The selected layer is locked");
        AffineTransform base;
        if (mask.linkedToLayer) base=sampleLayerAt(draft_,*layer,frame).transform;
        else if (layerProperties(*layer).artboardId) {
            const auto* board=findArtboard(draft_,*layerProperties(*layer).artboardId);
            if (!board) return fail("The mask's artboard is unavailable");
            if (board->geometry) base=board->geometry->transform;
            else {base.translationX=board->region.origin.x;base.translationY=board->region.origin.y;}
        }
        const auto baseInverse=inverse(base);
        if (!baseInverse) return fail("The mask transform is invalid");
        const auto source=compose(base,mask.transform);
        LayerContentBounds bounds;
        if (!include_world_rectangle(bounds,source,0,0,asset->pixels.width,asset->pixels.height) || !bounds.any)
            return fail("The mask bounds are invalid");
        const double cx=(bounds.left+bounds.right)/2,cy=(bounds.top+bounds.bottom)/2;
        AffineTransform world;
        switch (operation) {
        case FixedLayerTransform::rotate_180: world.m11=-1;world.m22=-1;break;
        case FixedLayerTransform::rotate_clockwise: world.m11=0;world.m21=-1;world.m12=1;world.m22=0;break;
        case FixedLayerTransform::rotate_counterclockwise: world.m11=0;world.m21=1;world.m12=-1;world.m22=0;break;
        case FixedLayerTransform::flip_horizontal: world.m11=-1;break;
        case FixedLayerTransform::flip_vertical: world.m22=-1;break;
        default:return fail("Unknown mask transform");
        }
        world.translationX=cx-world.m11*cx-world.m21*cy;
        world.translationY=cy-world.m12*cx-world.m22*cy;
        mask.transform=compose(compose(*baseInverse,world),source);
        if (!valid_layer_affine(mask.transform)) return fail("The resulting mask transform is invalid");
        const auto key=selected_;
        return edit([&](DocumentEditor& editor) {
            return editor.setLayerAppearance(key,std::move(appearance)).ok();
        },{DocumentChangeKind::properties,key});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to transform the mask");
    }
}

// The group mask is an independent document-space object. Its affine is
// transformed around its own mapped bounds; the coverage and child layers
// stay owned by the document and the change is a single reversible edit.
bool Artwork::transform_fixed_group_mask(FixedLayerTransform operation,iiSharedCanvas::FrameIndex frame)
{
    using namespace iiSharedCanvas;
    if (frame>=draft_.timeline.frameCount) return fail("The frame is out of range");
    const auto id=group_mask_edit_group_;
    const auto* group=draft_.relations.groups.find(id);
    if (!group || !group->mask || !group->mask->coverage) return fail("The group mask is unavailable");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transform)) return fail("The group mask is locked");
    try {
        auto mask=*group->mask;const auto domain=mask.coverage->domain();
        LayerContentBounds bounds;
        if (!include_world_rectangle(bounds,mask.transform,domain.origin.x,domain.origin.y,
                                     double(domain.origin.x)+domain.extent.width,
                                     double(domain.origin.y)+domain.extent.height) || !bounds.any)
            return fail("The group mask bounds are invalid");
        const auto cx=(bounds.left+bounds.right)/2,cy=(bounds.top+bounds.bottom)/2;
        AffineTransform world;
        switch (operation) {
        case FixedLayerTransform::rotate_180: world.m11=-1;world.m22=-1;break;
        case FixedLayerTransform::rotate_clockwise: world.m11=0;world.m21=-1;world.m12=1;world.m22=0;break;
        case FixedLayerTransform::rotate_counterclockwise: world.m11=0;world.m21=1;world.m12=-1;world.m22=0;break;
        case FixedLayerTransform::flip_horizontal: world.m11=-1;break;
        case FixedLayerTransform::flip_vertical: world.m22=-1;break;
        default:return fail("Unknown mask transform");
        }
        world.translationX=cx-world.m11*cx-world.m21*cy;
        world.translationY=cy-world.m12*cx-world.m22*cy;
        mask.transform=compose(world,mask.transform);
        if (!valid_layer_affine(mask.transform)) return fail("The resulting group mask transform is invalid");
        auto relations=draft_.relations;
        if (!relations.groups.setMask(id,std::move(mask))) return fail("Cannot transform the group mask");
        return edit([&](DocumentEditor& editor) {return editor.setSelectionLayerRelations(std::move(relations)).ok();},
                    {DocumentChangeKind::properties,id});
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to transform the group mask");}
}
} // namespace congregation::native

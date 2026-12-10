#include "Artwork.h"
#include "Scene/Scene3DMergePlan.h"
#include "Scene/Scene3DLayerCapture.h"
#include <Shared/Data.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// This validates detached input before the session takes ownership. The
// archive is opaque here; its scene and preview consistency belongs to the
// caller that prepared them with the scene codec and renderer.
bool valid_scene_payload(const ::RasterLayer& image,const std::vector<std::uint8_t>& archive,
                         std::size_t history_budget) noexcept {
    if (image.width<=0 || image.height<=0 || archive.empty() ||
        archive.size()>SerializationLimits{}.maximumScene3DBytes ||
        std::uint64_t(image.width)*std::uint64_t(image.height)!=image.pixels.size() ||
        image.pixels.size()>std::numeric_limits<std::size_t>::max()/sizeof(std::uint32_t)) return false;
    const auto pixels=image.pixels.size()*sizeof(std::uint32_t);
    return pixels<=history_budget && archive.size()<=history_budget-pixels;
}
}

bool Artwork::publish_3d_work_path(VectorAsset path,CanvasOrigin origin,std::string_view layer_id,
        std::string_view source_id,std::uint64_t expected_revision,std::uint64_t expected_generation) {
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || revision()!=expected_revision ||
        history_generation()!=expected_generation || selected_!=layer_id || selected_layers().size()!=1)
        return fail("The 3D layer or document changed before the work path was ready");
    const auto* layer=findLayer(draft_,std::string(layer_id));
    const auto* source=layer ? staticLayerSource(*layer) : nullptr;
    const auto* scene=source ? findRasterAsset(draft_,source->assetId) : nullptr;
    if (!source || source->assetId!=source_id || !scene || !scene->scene3D ||
        path.id.empty() || path.paths.empty() || findAsset(draft_,path.id))
        return fail("The work path or selected 3D source is unavailable");
    try {
        const auto previous=draft_.workPathAssetId;const auto id=path.id;
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertVectorAsset(id,path.viewport,std::move(path.paths)).ok()) return false;
            draft_.workPathAssetId=id;draft_.workPathOrigin=origin;
            draft_.workPathTransform=AffineTransform{};
            draft_.formatVersion.minor=CurrentFormatMinor;
            if (previous && findAsset(draft_,*previous) && assetReferences(draft_,*previous).empty() &&
                !editor.removeAsset(*previous).ok()) return false;
            return true;
        },{DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to publish the work path");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}

bool Artwork::insert_scene_3d(::RasterLayer preview,std::vector<std::uint8_t> archive,std::string name,
                              CanvasRegion target,std::uint64_t expected_revision) {
    if (!file_.isOpen() || !file_.document()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before adding a 3D layer");
    if (draft_.colorEncoding) return fail("This color mode requires a color-aware 3D conversion");
    if (revision()!=expected_revision) return fail("The document changed before the 3D layer was ready");
    const auto active=active_canvas_region();
    if (target.origin.x!=active.origin.x || target.origin.y!=active.origin.y ||
        target.extent.width!=active.extent.width || target.extent.height!=active.extent.height ||
        target.extent.width<=0 || target.extent.height<=0 || !valid_scene_payload(preview,archive,history_budget_))
        return fail("The 3D preview, source or destination exceeds its limits");
    try {
        const auto asset=uuid(),key=uuid();
        auto scene=std::make_shared<const std::vector<std::uint8_t>>(std::move(archive));
        const auto* selected=findLayer(draft_,selected_);
        const auto board=selected ? layerProperties(*selected).artboardId : std::nullopt;
        const double scale_x=double(target.extent.width)/preview.width;
        const double scale_y=double(target.extent.height)/preview.height;
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(asset,std::move(preview)).ok()) return false;
            auto* inserted=findRasterAsset(draft_,asset);
            if (!inserted) return false;
            inserted->scene3D=std::move(scene);
            LayerProperties properties{key,std::move(name)};
            properties.artboardId=board;
            properties.transform.m11=scale_x; properties.transform.m22=scale_y;
            if (!board) {
                properties.transform.translationX=target.origin.x;
                properties.transform.translationY=target.origin.y;
            }
            if (!editor.insertLayer(StaticBitmapLayer{std::move(properties),StaticSource{asset}}).ok()) return false;
            selected_=key; return true;
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to insert the 3D layer");
    } catch (const std::exception& error) {
        restore_draft(); bind(); return fail(error.what());
    }
}

bool Artwork::convert_raster_to_scene_3d(::RasterLayer preview,std::vector<std::uint8_t> archive,
                                         std::string_view layer_id,std::string_view asset_id,
                                         std::uint64_t expected_revision) {
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || revision()!=expected_revision ||
        selected_!=layer_id || selected_layers().size()!=1 || !valid_scene_payload(preview,archive,history_budget_))
        return fail("The selected layer changed or cannot be converted to a 3D layer");
    try {
        const auto* layer=findLayer(draft_,std::string(layer_id));
        const auto* source=layer ? staticLayerSource(*layer) : nullptr;
        const auto* original=findRasterAsset(draft_,std::string(asset_id));
        if (!layer || draft_.colorEncoding || !std::holds_alternative<StaticBitmapLayer>(*layer) || !source || source->assetId!=asset_id ||
            !original || original->scene3D || original->pixels.width!=preview.width || original->pixels.height!=preview.height)
            return fail("Select one ordinary static raster layer for the 3D mesh");
        const auto locks=draft_.relations.locks.effective(draft_,std::string(layer_id));
        if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency) ||
            hasLayerLock(locks,LayerLock::Structure))
            return fail("Unlock the selected raster layer before creating a 3D mesh");
        auto properties=layerProperties(*layer);const auto replacement=uuid();
        auto scene=std::make_shared<const std::vector<std::uint8_t>>(std::move(archive));
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(replacement,std::move(preview)).ok()) return false;
            auto* inserted=findRasterAsset(draft_,replacement);if (!inserted) return false;
            inserted->scene3D=std::move(scene);
            if (!editor.replaceLayer(std::string(layer_id),StaticBitmapLayer{std::move(properties),StaticSource{replacement}}).ok())
                return false;
            if (assetReferences(draft_,std::string(asset_id)).empty() && !editor.removeAsset(std::string(asset_id)).ok())
                return false;
            return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to convert the 3D layer");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
    }
}
bool Artwork::insert_scene_3d_over_layers(::RasterLayer preview,std::vector<std::uint8_t> archive,
    std::span<const std::string> layers,CanvasRegion region,std::size_t maximum_layers,
    std::size_t maximum_pixels,std::uint64_t maximum_work,std::uint64_t expected_revision,std::string name)
{
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || revision()!=expected_revision ||
        !valid_scene_payload(preview,archive,history_budget_) || preview.width!=region.extent.width ||
        preview.height!=region.extent.height)
        return fail("The 3D source, destination or document changed");
    try {
        const auto selection=selected_layers();
        if (selection.size()!=layers.size() || !std::equal(selection.begin(),selection.end(),layers.begin()))
            return fail("The 3D source layer selection changed");
        auto plan=plan_scene_3d_layer_capture(draft_,layers,selected_,region,maximum_layers,maximum_pixels,maximum_work);
        if (!plan) return fail(plan.error());
        const auto asset=uuid(),key=uuid();
        auto scene=std::make_shared<const std::vector<std::uint8_t>>(std::move(archive));
        LayerProperties properties{key,std::move(name)};properties.artboardId=plan->artboard;
        if (!plan->artboard) {
            properties.transform.translationX=region.origin.x;properties.transform.translationY=region.origin.y;
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& id:plan->layers) if (!editor.setLayerVisible(id,false).ok()) return false;
            if (!editor.insertRasterAsset(asset,std::move(preview)).ok()) return false;
            auto* inserted=findRasterAsset(draft_,asset);if (!inserted) return false;
            inserted->scene3D=std::move(scene);draft_.formatVersion={CurrentFormatMajor,CurrentFormatMinor};
            // Insertion and membership must be staged together: an ungrouped
            // intermediate layer would split the parent's contiguous span.
            draft_.layers.insert(draft_.layers.begin()+static_cast<std::ptrdiff_t>(plan->insertion_index),
                StaticBitmapLayer{std::move(properties),StaticSource{asset}});
            if (!plan->group.empty() && !draft_.relations.groups.assign(key,plan->group)) return false;
            if (!validate(draft_).ok()) return false;
            selected_=key;return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to publish the 3D layer");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
    }
}

bool Artwork::update_scene_3d(::RasterLayer preview,std::vector<std::uint8_t> archive,
                              std::string_view layer_id,std::string_view asset_id,std::uint64_t expected_revision) {
    if (!file_.isOpen() || !file_.document()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before editing the 3D layer");
    if (revision()!=expected_revision || selected_!=layer_id) return fail("The 3D layer changed before publication");
    if (!valid_scene_payload(preview,archive,history_budget_)) return fail("The 3D scene or preview exceeds its limits");
    try {
        const auto* item=findLayer(draft_,std::string(layer_id));
        const auto* source=item ? staticLayerSource(*item) : nullptr;
        auto* raster=findRasterAsset(draft_,std::string(asset_id));
        if (!item || !std::holds_alternative<StaticBitmapLayer>(*item) || !source || source->assetId!=asset_id ||
            !raster || !raster->scene3D || assetReferences(draft_,std::string(asset_id)).size()!=1)
            return fail("Select one independent 3D layer");
        const auto locks=draft_.relations.locks.effective(draft_,std::string(layer_id));
        if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency))
            return fail("Unlock the 3D layer before editing it");
        auto scene=std::make_shared<const std::vector<std::uint8_t>>(std::move(archive));
        const auto selection=selected_;
        raster->pixels=std::move(preview); raster->scene3D=std::move(scene);
        draft_.formatVersion={CurrentFormatMajor,CurrentFormatMinor};
        return commit(selection,std::nullopt,{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to update the 3D layer");
    } catch (const std::exception& error) {
        restore_draft(); bind(); return fail(error.what());
    }
}

bool Artwork::rasterize_selected_scene_3d() {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before rasterizing");
    try {
        struct Replacement {std::string layer,old_asset,new_asset; LayerProperties properties; ::RasterLayer pixels;};
        const auto selected=selected_layers();
        if (selected.empty()) return fail("Select a 3D layer to rasterize");
        std::vector<Replacement> prepared; prepared.reserve(selected.size());
        std::set<std::string> old_assets;
        for (const auto& id:selected) {
            const auto* item=findLayer(draft_,id); const auto* source=item ? staticLayerSource(*item) : nullptr;
            const auto* raster=source ? findRasterAsset(draft_,source->assetId) : nullptr;
            if (!item || !std::holds_alternative<StaticBitmapLayer>(*item) || !raster || !raster->scene3D)
                return fail("Select only 3D layers to rasterize");
            const auto locks=draft_.relations.locks.effective(draft_,id);
            if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Structure))
                return fail("Unlock the selected layers before rasterizing");
            old_assets.insert(source->assetId);
            prepared.push_back({id,source->assetId,uuid(),layerProperties(*item),raster->pixels});
        }
        return edit([&](DocumentEditor& editor) {
            for (auto& replacement:prepared) {
                if (!editor.insertRasterAsset(replacement.new_asset,std::move(replacement.pixels)).ok() ||
                    !editor.replaceLayer(replacement.layer,StaticBitmapLayer{std::move(replacement.properties),
                                         StaticSource{replacement.new_asset}}).ok()) return false;
            }
            for (const auto& asset:old_assets)
                if (findAsset(draft_,asset) && assetReferences(draft_,asset).empty() && !editor.removeAsset(asset).ok())
                    return false;
            return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to rasterize 3D layers");
    } catch (const std::exception& error) {
        restore_draft(); bind(); return fail(error.what());
    }
}

bool Artwork::merge_scene_3d(::RasterLayer preview,std::vector<std::uint8_t> archive,std::span<const std::string> layers,
                             std::size_t maximum_layers,std::uint64_t expected_revision) {
    if (!file_.isOpen() || !file_.document()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before merging 3D layers");
    if (revision()!=expected_revision || !valid_scene_payload(preview,archive,history_budget_))
        return fail("The document changed or the merged 3D scene exceeds its budget");
    try {
        const auto selection=selected_layers();
        if (selection.size()!=layers.size() || !std::equal(selection.begin(),selection.end(),layers.begin()))
            return fail("The 3D layer selection changed before the merge");
        auto plan=plan_scene_3d_merge(draft_,layers,selected_,maximum_layers);
        if (!plan) return fail(plan.error());
        if (preview.width!=int(plan->width) || preview.height!=int(plan->height))
            return fail("The merged 3D preview has an unexpected size");
        const auto active=selected_,new_asset=uuid();
        const auto* target=findLayer(draft_,active);
        if (!target) return fail("The active 3D layer is unavailable");
        auto properties=layerProperties(*target);
        auto scene=std::make_shared<const std::vector<std::uint8_t>>(std::move(archive));
        const std::set<std::string> old_assets(plan->assets.begin(),plan->assets.end());
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(new_asset,std::move(preview)).ok()) return false;
            auto* inserted=findRasterAsset(draft_,new_asset);if (!inserted) return false;
            inserted->scene3D=std::move(scene);
            if (!editor.replaceLayer(active,StaticBitmapLayer{std::move(properties),StaticSource{new_asset}}).ok()) return false;
            for (const auto& id:plan->layers) if (id!=active && !editor.removeLayer(id).ok()) return false;
            for (const auto& asset:old_assets)
                if (findAsset(draft_,asset) && assetReferences(draft_,asset).empty() && !editor.removeAsset(asset).ok()) return false;
            selected_=active;return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to merge 3D layers");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
    }
}
} // namespace congregation::native

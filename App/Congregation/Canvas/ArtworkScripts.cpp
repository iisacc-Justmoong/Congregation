#include "Artwork.h"
#include <iiFileProvider>
#include <algorithm>
#include <new>
#include <unordered_set>
#include <utility>
#include <vector>

namespace congregation::native {
using namespace iiSharedCanvas;
// Execute the detached plan under the document owner's normal publication
// boundary. Input selection, hidden layer state and unrelated assets survive;
// failure restores the complete draft and does not publish a partial cleanup.
bool Artwork::delete_empty_layers(const EmptyLayerCleanupLimits& limits) {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before cleaning layers");
    try {
        const auto planned=EmptyLayerCleanup{}.execute(draft_,limits);
        if (!planned.ok()) return fail(planned.error);
        if (planned.plan.sourceRevision!=draft_.authorship.revision()) return fail("The document changed during layer inspection");
        if (planned.plan.layers.empty() && planned.plan.groups.empty()) {error_.clear();return true;}
        const std::unordered_set<std::string> removed(planned.plan.layers.begin(),planned.plan.layers.end());
        // Relationship removal uses the tree's existing invariants. Bound its
        // worst-case repeated traversal before entering the transaction.
        const auto relation_count=draft_.relations.groups.groups().size()+draft_.relations.groups.memberships().size()+
            draft_.relations.links.edges().size()+draft_.relations.locks.layers().size()+draft_.relations.slices.size()+1;
        if (removed.size()>limits.maximumRelationships/relation_count)
            return fail("Empty-layer cleanup exceeds its relationship budget");
        std::unordered_set<std::string> candidates;
        const auto gather_layer_assets=[](const Layer& layer,std::unordered_set<std::string>& into) {
            if (const auto* source=staticLayerSource(layer)) into.insert(source->assetId);
            const auto& appearance=layerProperties(layer).appearance;
            for (const auto* mask:{&appearance.rasterMask,&appearance.vectorMask,&appearance.filterMask})
                if (*mask) into.insert((*mask)->assetId);
            for (const auto& entry:appearance.maskStack) into.insert(entry.mask.assetId);
            if (const auto* video=std::get_if<VideoLayer>(&layer))
                for (const auto& frame:video->playback.editedFrames) into.insert(frame.assetId);
            if (const auto* dynamic=std::get_if<DynamicBitmapLayer>(&layer)) {
                for (const auto& frame:dynamic->originalFrames) into.insert(frame.assetId);
                if (dynamic->sourceFootage)
                    for (const auto& id:dynamic->sourceFootage->frames) into.insert(id);
            }
        };
        for (const auto& layer:draft_.layers)
            if (removed.contains(layerProperties(layer).id)) gather_layer_assets(layer,candidates);
        for (const auto& frame:draft_.frames) for (const auto& key:frame.keyframes)
            if (removed.contains(key.layerId)) candidates.insert(key.assetId);
        const bool published=edit([&](DocumentEditor&) {
            for (const auto& id:planned.plan.layers) draft_.relations.removeLayer(id);
            for (const auto& id:planned.plan.groups) {
                draft_.relations.links.removeNodePreservingLinks(id);
                if (!draft_.relations.groups.erase(id)) return false;
            }
            std::erase_if(draft_.layers,[&](const auto& layer) {return removed.contains(layerProperties(layer).id);});
            for (auto& frame:draft_.frames)
                std::erase_if(frame.keyframes,[&](const auto& key) {return removed.contains(key.layerId);});
            std::erase_if(draft_.frames,[](const auto& frame) {return frame.keyframes.empty();});

            // Keep every still-owned reference, including the current work
            // path and patterns of even currently unused fill assets. Only
            // assets owned by removed layers are eligible for collection.
            std::unordered_set<std::string> retained;
            if (draft_.workPathAssetId) retained.insert(*draft_.workPathAssetId);
            for (const auto& layer:draft_.layers) gather_layer_assets(layer,retained);
            for (const auto& frame:draft_.frames) for (const auto& key:frame.keyframes) retained.insert(key.assetId);
            for (const auto& asset:draft_.assets)
                if (const auto* fill=std::get_if<FillLayerContent>(&asset);fill && !fill->patternAssetId.empty())
                    retained.insert(fill->patternAssetId);
            std::erase_if(draft_.assets,[&](const auto& asset) {
                return candidates.contains(assetId(asset)) && !retained.contains(assetId(asset));
            });
            if (!selected_.empty() && !findLayer(draft_,selected_))
                selected_=draft_.layers.empty() ? std::string{} : layerProperties(draft_.layers.back()).id;
            return true;
        },{DocumentChangeKind::structure});
        if (published) reconcile_layer_selection();
        return published;
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to clean empty layers");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}

// The detached SDK plan owns all generated frames before this owner moves
// existing assets into their final order. Publication is one explicit scene
// transaction because a masked 3D preview is intentionally rasterized too.
std::optional<std::size_t> Artwork::flatten_layer_appearance(AppearanceBakeKind kind,const AppearanceBakeLimits& limits) {
    if (!file_.isOpen()) {fail("The working file is unavailable");return {};}
    if (stroke_active() || layer_mask_selected()) {fail("Finish the current interaction before flattening appearance");return {};}
    try {
        auto baked=AppearanceBake{}.execute(draft_,kind,limits);
        if (!baked.ok()) {fail(baked.error);return {};}
        const auto skipped=baked.lockedLayers.size();
        if (baked.layers.empty()) {error_.clear();return skipped;}
        if (recovery_.empty()) {fail("The working session has no identity");return {};}
        const auto prefix=std::string("appearance-")+iiFileProvider::native::sha256(path_text(recovery_))+"-"+
            std::to_string(file_.revision());
        DocumentHistoryLimits historyLimits;
        historyLimits.maximumBytes=history_budget_;historyLimits.maximumEntries=1;
        historyLimits.maximumBitmapInputBytes=history_budget_;
        DocumentHistory transaction(draft_,historyLimits);
        const auto applied=transaction.applyAppearanceBake(std::move(baked),prefix);
        if (!applied.ok() || !applied.changed) {
            restore_draft();bind();
            fail(applied.ok() ? "Flattening did not change the document" : std::string(applied.message()));return {};
        }
        if (!commit(selected_,std::nullopt,{DocumentChangeKind::structure},true)) return {};
        return skipped;
    } catch (const std::bad_alloc&) {restore_draft();bind();fail("Insufficient memory to flatten layer appearance");return {};}
      catch (const std::exception& error) {restore_draft();bind();fail(error.what());return {};}
}
} // namespace congregation::native

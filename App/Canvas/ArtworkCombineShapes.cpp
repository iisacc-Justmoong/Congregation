#include "Artwork.h"

#include <iiFileProvider>
#include <algorithm>
#include <cmath>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// Plan all vector geometry from immutable source values before publishing an
// owned compound shape. The original paths and affine matrices stay exact;
// the SDK's renderer evaluates the expression at output sampling resolution.
bool Artwork::combine_selected_shapes(ShapeBooleanOperation operation)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    if (draft_.canvasMode != CanvasMode::Finite || !draft_.artboards.empty() ||
        !draft_.relations.groups.groups().empty())
        return fail("Shape combination currently requires a finite document without groups or artboards");
    std::string previous_active;
    bool changed_active=false;
    try {
        previous_active=selected_;
        const auto ids=selected_layers();
        if (ids.size()<2) return fail("Select at least two vector shape layers");
        const auto first=std::ranges::find_if(draft_.layers,[&](const Layer& value) {
            return layerProperties(value).id==ids.front();
        });
        if (first==draft_.layers.end() || std::size_t(draft_.layers.end()-first)<ids.size())
            return fail("Selected shape layers are unavailable");
        const auto index=std::size_t(first-draft_.layers.begin());
        for (std::size_t i=0;i<ids.size();++i)
            if (layerProperties(draft_.layers[index+i]).id!=ids[i]) return fail("Select contiguous shape layers");
        const std::set<std::string> selected(ids.begin(),ids.end());
        for (const auto& link : draft_.relations.links.edges())
            if (selected.contains(link.first) || selected.contains(link.second))
                return fail("Unlink the selected layers before combining shapes");
        for (const auto& frame : draft_.frames)
            for (const auto& key : frame.keyframes)
                if (selected.contains(key.layerId)) return fail("Animated shape layers cannot be combined");
        std::vector<ShapeOperand> operands; operands.reserve(ids.size());
        std::set<std::string> old_assets;
        std::optional<std::uint32_t> fill;
        std::size_t commands=0;
        constexpr std::size_t maximum_commands=262144;
        for (const auto& id : ids) {
            const auto* layer=findLayer(draft_,id);
            const auto* vector=layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
            if (!vector || layerRole(*layer)!=LayerRole::Artwork) return fail("Each selected layer must be a static vector shape");
            const auto& p=vector->properties;
            if (!p.visible || p.opacity!=1 || p.blendMode!=RasterBlendMode::SourceOver ||
                p.appearance!=LayerAppearance{} || p.frameRange || !p.motion.empty() || p.artboardId ||
                draft_.relations.locks.effective(draft_,id)!=LayerLock::None)
                return fail("The selected shapes have unsupported effects, timing, visibility or locks");
            const auto& t=p.transform;
            const auto determinant=t.m11*t.m22-t.m12*t.m21;
            if (!std::isfinite(t.m11)||!std::isfinite(t.m12)||!std::isfinite(t.m21)||!std::isfinite(t.m22)||
                !std::isfinite(t.translationX)||!std::isfinite(t.translationY)||!std::isfinite(determinant)||determinant==0)
                return fail("A shape transform is invalid");
            const auto* asset=findVectorAsset(draft_,vector->content.assetId);
            if (!asset || asset->paths.empty()) return fail("A vector shape asset is unavailable");
            const auto accept_color=[&](std::uint32_t value) {
                if (!fill) { fill=value; return true; }
                return *fill==value;
            };
            if (asset->shape && !accept_color(asset->shape->color)) return fail("Selected shapes require the same fill color");
            for (const auto& path : asset->paths) {
                if (path.commands.size()>maximum_commands-commands) return fail("Shape geometry exceeds the work budget");
                commands+=path.commands.size();
                if (!path.fill || path.stroke || (!asset->shape && !accept_color(path.fill->argb)))
                    return fail("Selected shapes require closed, uniformly filled paths without strokes");
            }
            old_assets.insert(vector->content.assetId);
            operands.push_back({asset,t});
        }
        if (!fill || recovery_.empty()) return fail("The shape session or fill is unavailable");
        const auto session=iiFileProvider::native::sha256(path_text(recovery_));
        std::string new_asset,new_layer;
        for (std::size_t n=0;n<65536 && (new_asset.empty() || new_layer.empty());++n) {
            const auto suffix=session+"-"+std::to_string(file_.revision())+"-"+std::to_string(n);
            const auto candidate_asset="combined-shape-asset-"+suffix;
            const auto candidate_layer="combined-shape-layer-"+suffix;
            if (!findAsset(draft_,candidate_asset) && !findAudioAsset(draft_,candidate_asset) &&
                !findLayer(draft_,candidate_layer) && !findAudioTrack(draft_,candidate_layer)) {
                new_asset=candidate_asset;new_layer=candidate_layer;
            }
        }
        if (new_asset.empty() || new_layer.empty()) return fail("Cannot allocate shape identities");
        auto plan=ShapeCombinationPlan{}(operands,operation,new_asset,draft_.extent,*fill);
        if (!plan.ok()) return fail(plan.error);
        const auto* active=findLayer(draft_,selected_);
        if (!active) return fail("The active shape is unavailable");
        auto properties=layerProperties(*active);properties.id=new_layer;properties.transform={};
        const auto before_selection=selected_;
        const auto rollback=[&](std::string message) {
            restore_draft();selected_=before_selection;(void)bind();return fail(std::move(message));
        };
        DocumentHistory pending(draft_);
        auto inserted=pending.insertLayerWithAsset(std::move(plan.asset),
            StaticVectorLayer{std::move(properties),StaticSource{new_asset}},index);
        if (!inserted.ok() || !inserted.changed)
            return rollback(inserted.ok()?"Cannot create the compound shape":std::string(inserted.message()));
        DocumentEditor editor(draft_);
        for (const auto& id : ids)
            if (!editor.removeLayer(id).ok()) return rollback(editor.lastResult().message);
        for (const auto& id : old_assets)
            if (findAsset(draft_,id) && assetReferences(draft_,id).empty() && !editor.removeAsset(id).ok())
                return rollback(editor.lastResult().message);
        selected_=std::move(new_layer);changed_active=true;
        return commit(before_selection,std::nullopt,{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();if(changed_active)selected_.swap(previous_active);
        (void)bind();return fail("Insufficient memory to combine shapes");
    } catch (const std::exception& error) {
        restore_draft();if(changed_active)selected_.swap(previous_active);
        (void)bind();return fail(error.what());
    }
}
} // namespace congregation::native

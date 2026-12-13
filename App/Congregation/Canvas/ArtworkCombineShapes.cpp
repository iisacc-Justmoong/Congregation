#include "Artwork.h"
#include "ArtworkCombineShapes.h"

#include <iiFileProvider>
#include <algorithm>
#include <cmath>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Check only detached document data. The owner controls selection and edits;
// the same scope rules drive both the menu state and the transaction. A
// nonempty return value explains why the relationships cannot be retained.
std::string shape_scope_error(const Document& document,const std::vector<std::string>& ids)
{
    if (document.canvasMode!=CanvasMode::Finite) return "Shape combination requires a finite document";
    if (ids.size()<2) return "Select at least two vector shape layers";
    const auto first=std::ranges::find_if(document.layers,[&](const Layer& value) {
        return layerProperties(value).id==ids.front();
    });
    if (first==document.layers.end() || std::size_t(document.layers.end()-first)<ids.size())
        return "Selected shape layers are unavailable";
    const auto index=std::size_t(first-document.layers.begin());
    const auto parent=document.relations.groups.groupOf(ids.front());
    const auto board=layerProperties(*first).artboardId;
    const std::set<std::string> selected(ids.begin(),ids.end());
    for (std::size_t i=0;i<ids.size();++i) {
        const auto& layer=document.layers[index+i];
        const auto& p=layerProperties(layer);
        if (p.id!=ids[i]) return "Select contiguous shape layers";
        if (document.relations.groups.groupOf(p.id)!=parent || p.artboardId!=board)
            return "Select shapes in the same group and artboard";
        if (!std::holds_alternative<StaticVectorLayer>(layer) || layerRole(layer)!=LayerRole::Artwork)
            return "Each selected layer must be a static vector shape";
        if (!p.visible || p.opacity!=1 || p.blendMode!=RasterBlendMode::SourceOver ||
            p.appearance!=LayerAppearance{} || p.frameRange || !p.motion.empty() ||
            document.relations.locks.effective(document,p.id)!=LayerLock::None)
            return "The selected shapes have unsupported effects, timing, visibility or locks";
    }
    for (const auto& link:document.relations.links.edges())
        if (selected.contains(link.first) || selected.contains(link.second))
            return "Unlink the selected layers before combining shapes";
    for (const auto& frame:document.frames)
        for (const auto& key:frame.keyframes)
            if (selected.contains(key.layerId)) return "Animated shape layers cannot be combined";
    std::size_t slices=0;
    for (const auto& slice:document.relations.slices)
        if (selected.contains(slice.layerId) && ++slices>1)
            return "Multiple layer-based slices cannot share one combined shape";
    // A later clipped sibling depends on the last selected shape as its
    // original base. Combining would silently replace that coverage.
    for (std::size_t i=index+ids.size();i<document.layers.size();++i) {
        const auto& p=layerProperties(document.layers[i]);
        if (document.relations.groups.groupOf(p.id)!=parent || p.artboardId!=board ||
            layerRole(document.layers[i])!=LayerRole::Artwork) continue;
        if (p.appearance.clippedToBelow) return "Release the dependent clipping mask before combining shapes";
        break;
    }
    return {};
}
}

bool can_combine_shape_layers(const Document& document,const std::vector<std::string>& ids) noexcept
{
    try { return shape_scope_error(document,ids).empty(); }
    catch (...) { return false; }
}

// Plan all vector geometry from immutable source values before publishing an
// owned compound shape. The original paths and affine matrices stay exact;
// the SDK's renderer evaluates the expression at output sampling resolution.
bool Artwork::combine_selected_shapes(ShapeBooleanOperation operation)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    std::string previous_active;
    bool changed_active=false;
    try {
        if (stroke_active() || layer_mask_selected() || group_mask_selected() || selected_nodes_include_group())
            return fail("Select individual shape layers and finish the current interaction first");
        previous_active=selected_;
        const auto ids=selected_layers();
        if (auto error=shape_scope_error(draft_,ids); !error.empty()) return fail(std::move(error));
        const auto first=std::ranges::find_if(draft_.layers,[&](const Layer& value) {
            return layerProperties(value).id==ids.front();
        });
        const auto index=std::size_t(first-draft_.layers.begin());
        const std::set<std::string> selected(ids.begin(),ids.end());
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
                !findLayer(draft_,candidate_layer) && !findAudioTrack(draft_,candidate_layer) &&
                !draft_.relations.groups.find(candidate_layer)) {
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
        // Install the new layer, group membership, empty-group anchors and an
        // optional slice together. An intermediate root-layer insertion can
        // split a group's canonical span and fail validation.
        auto relations=draft_.relations;
        std::vector<std::string> anchors;
        for (const auto& group:relations.groups.groups())
            if (selected.contains(group.emptyAboveLayerId)) anchors.push_back(group.id);
        for (const auto& id:anchors)
            if (!relations.groups.setEmptyGroupAnchor(id,ids.front()))
                return fail("Cannot preserve an empty group position");
        for (auto& slice:relations.slices)
            if (selected.contains(slice.layerId)) slice.layerId=ids.front();
        for (std::size_t i=1;i<ids.size();++i) relations.removeLayer(ids[i]);
        relations.renameLayer(ids.front(),new_layer);
        draft_.assets.emplace_back(std::move(plan.asset));
        draft_.layers[index]=StaticVectorLayer{std::move(properties),StaticSource{new_asset}};
        draft_.layers.erase(draft_.layers.begin()+static_cast<std::ptrdiff_t>(index+1),
                            draft_.layers.begin()+static_cast<std::ptrdiff_t>(index+ids.size()));
        draft_.relations=std::move(relations);
        draft_.formatVersion.minor=CurrentFormatMinor;
        if (!validate(draft_).ok()) return rollback("The combined shape would make the document invalid");
        DocumentEditor editor(draft_);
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
#if CONGREGATION_LAYER_SLICE_API
bool Artwork::merge_shape_components(ShapeMergeLimits limits,std::uint64_t expected_revision)
{
    if (selected_nodes_include_group()) return fail("Select an individual shape layer");
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || revision()!=expected_revision ||
        selected_layers().size()!=1) return fail("Select one compound shape and finish the current interaction");
    try {
        const auto* layer=findLayer(draft_,selected_);
        const auto* vector=layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
        const auto* asset=vector ? findVectorAsset(draft_,vector->content.assetId) : nullptr;
        if (!vector || !asset || !asset->shape) return fail("Select one compound vector shape");
        const auto locks=draft_.relations.locks.effective(draft_,selected_);
        if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency) ||
            hasLayerLock(locks,LayerLock::Structure)) return fail("Unlock the shape before merging its components");
        limits.maximumSegments=std::min(limits.maximumSegments,history_budget_/64);
        auto result=ShapeMerge{}.execute({*asset,limits});
        if (!result.ok()) return fail(result.error);
        return publish_merged_shape(std::move(result.asset),selected_,asset->id,expected_revision);
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to merge shape components");}
      catch (const std::exception& error) {return fail(error.what());}
}

bool Artwork::publish_merged_shape(VectorAsset result,std::string_view source_layer,
                                   std::string_view source_asset,std::uint64_t expected_revision)
{
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || selected_nodes_include_group() ||
        revision()!=expected_revision || selected_layers().size()!=1 || selected_!=source_layer)
        return fail("The document or selected shape changed; request the merge again");
    try {
        const auto* layer=findLayer(draft_,selected_);
        const auto* vector=layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
        const auto* asset=vector ? findVectorAsset(draft_,vector->content.assetId) : nullptr;
        if (!vector || !asset || !asset->shape || asset->id!=source_asset || result.id!=source_asset ||
            result.shape || result.paths.empty() || result.viewport.width!=asset->viewport.width ||
            result.viewport.height!=asset->viewport.height)
            return fail("The detached shape result no longer matches its source");
        const auto locks=draft_.relations.locks.effective(draft_,selected_);
        if (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency) ||
            hasLayerLock(locks,LayerLock::Structure)) return fail("Unlock the shape before merging its components");
        const std::string previous=asset->id,layerId=selected_;
        std::string next;
        for (std::size_t n=1;n<=65536;++n) {
            auto candidate="merged-shape-"+std::to_string(expected_revision)+"-"+std::to_string(n);
            if (!findAsset(draft_,candidate) && !findAudioAsset(draft_,candidate)) {next=std::move(candidate);break;}
        }
        if (next.empty()) return fail("Shape asset identities are exhausted");
        auto properties=vector->properties;
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertVectorAsset(next,result.viewport,std::move(result.paths)).ok() ||
                !editor.replaceLayer(layerId,StaticVectorLayer{std::move(properties),StaticSource{next}}).ok()) return false;
            if (assetReferences(draft_,previous).empty() && !editor.removeAsset(previous).ok()) return false;
            return true;
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to merge shape components");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}
#endif
} // namespace congregation::native

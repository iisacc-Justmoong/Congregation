#include "Scene3DMergePlan.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <set>

namespace congregation::native {
std::expected<Scene3DMergePlan,std::string> plan_scene_3d_merge(const iiSharedCanvas::Document& document,
    std::span<const std::string> selected,std::string_view active,std::size_t maximum_layers) {
    using namespace iiSharedCanvas;
    if (selected.size()<2 || selected.size()>maximum_layers) return std::unexpected("Select at least two 3D layers");
    try {
        Scene3DMergePlan plan;std::set<std::string_view> seen;
        std::optional<std::array<double,6>> reference;
        std::optional<std::string> board,group;bool first=true,active_found=false;
        for (const auto& id:selected) {
            if (!seen.insert(id).second) return std::unexpected("The 3D layer selection contains duplicates");
            const auto* layer=findLayer(document,id);const auto* source=layer ? staticLayerSource(*layer) : nullptr;
            const auto* asset=source ? findRasterAsset(document,source->assetId) : nullptr;
            if (!layer || !std::holds_alternative<StaticBitmapLayer>(*layer) || !asset || !asset->scene3D ||
                asset->pixels.width<=0 || asset->pixels.height<=0)
                return std::unexpected("Select only 3D layers");
            const auto& p=layerProperties(*layer);const auto locks=document.relations.locks.effective(document,id);
            if (!p.visible || p.opacity!=1 || p.blendMode!=RasterBlendMode::SourceOver || !(p.appearance==LayerAppearance{}) ||
                p.frameRange || !p.motion.empty() || hasLayerLock(locks,LayerLock::Structure) ||
                hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency))
                return std::unexpected("Merge requires visible, unlocked 3D layers without masks, effects or animation");
            const auto current_group=document.relations.groups.groupOf(id);
            if (first) {board=p.artboardId;group=current_group;first=false;}
            else if (p.artboardId!=board || current_group!=group.value_or(std::string{}))
                return std::unexpected("3D layers must share a canvas and group");
            const auto& t=p.transform;
            const std::array transform{double(t.m11)*asset->pixels.width,double(t.m12)*asset->pixels.width,
                double(t.m21)*asset->pixels.height,double(t.m22)*asset->pixels.height,double(t.translationX),double(t.translationY)};
            for (double value:transform) if (!std::isfinite(value)) return std::unexpected("Invalid 3D layer transform");
            if (!reference) reference=transform;
            else for (std::size_t i=0;i<transform.size();++i) {
                const auto scale=std::max({1.,std::abs(transform[i]),std::abs((*reference)[i])});
                if (std::abs(transform[i]-(*reference)[i])>scale*1e-9)
                    return std::unexpected("3D layers must occupy the same transformed canvas");
            }
            if (id==active) {plan.active_index=plan.layers.size();plan.width=std::uint32_t(asset->pixels.width);
                plan.height=std::uint32_t(asset->pixels.height);active_found=true;}
            plan.layers.push_back(id);plan.assets.push_back(source->assetId);plan.archives.push_back(asset->scene3D);
        }
        if (!active_found) return std::unexpected("The active 3D layer is not selected");
        return plan;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to plan the 3D merge");}
}
} // namespace congregation::native

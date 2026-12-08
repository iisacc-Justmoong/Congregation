#include "Artwork.h"
#include <iiFileProvider>
#include <algorithm>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

bool Artwork::rasterize_layer_content(LayerRasterizationMode mode,FrameIndex frame) {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction before rasterizing");
    if (mode!=LayerRasterizationMode::all && selected_nodes_include_group())
        return fail("Select individual layer contents before rasterizing");
    const auto initial_revision=file_.revision();
    try {
        const auto selected=selected_layers();
        constexpr std::size_t maximum_pixels=64ULL*1024*1024,maximum_work=2'000'000'000ULL;
        constexpr std::size_t maximum_layers=1024,maximum_frames=200'000;
        auto prepared=prepare_layer_rasterization({draft_,selected,frame,mode,
            std::min(maximum_pixels,history_budget_/8),history_budget_/2,maximum_layers,maximum_frames,maximum_work});
        if (!prepared) return fail(prepared.error());
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session=iiFileProvider::native::sha256(path_text(recovery_));
        std::set<std::string> allocated,originals;
        std::vector<std::string> replacements;replacements.reserve(prepared->size());
        std::size_t identity=0;
        for (const auto& item:*prepared) {
            for (const auto& asset:item.original_assets) originals.insert(asset);
            std::string candidate;
            while (identity<65536) {
                candidate="rasterized-layer-"+session+"-"+std::to_string(initial_revision)+"-"+std::to_string(identity++);
                if (!findAsset(draft_,candidate) && !findAudioAsset(draft_,candidate) && allocated.insert(candidate).second) break;
                candidate.clear();
            }
            if (candidate.empty()) return fail("Cannot allocate a unique raster asset identity");
            replacements.push_back(std::move(candidate));
        }
        return edit([&](DocumentEditor& editor) {
            for (std::size_t i=0;i<prepared->size();++i) {
                auto& item=(*prepared)[i];bool inserted=false;
                if (item.chunks) {
                    item.chunks->id=replacements[i];
                    inserted=editor.insertChunkedRasterAsset(std::move(*item.chunks)).ok();
                } else inserted=editor.insertRasterAsset(replacements[i],std::move(item.pixels)).ok();
                if (inserted && item.native_color) {
                    auto* asset=findRasterAsset(draft_,replacements[i]);
                    if (!asset) return false;
                    asset->nativeColor=std::move(item.native_color);
                }
                if (!inserted || !editor.replaceLayer(item.layer_id,
                    StaticBitmapLayer{std::move(item.properties),StaticSource{replacements[i]}}).ok()) return false;
            }
            for (const auto& asset:originals)
                if (findAsset(draft_,asset) && assetReferences(draft_,asset).empty() && !editor.removeAsset(asset).ok())
                    return false;
            return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {
        if (file_.revision()!=initial_revision) return true;
        restore_draft();bind();return fail("Insufficient memory to rasterize layers");
    } catch (const std::exception& error) {
        if (file_.revision()!=initial_revision) return true;
        restore_draft();bind();return fail(error.what());
    }
}
} // namespace congregation::native

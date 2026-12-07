#include "Artwork.h"
#include "GroupVectorMaskRasterization.h"
#include "VectorMaskRasterization.h"
#include <iiFileProvider>
#include <algorithm>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// Each replacement owns its detached pixels and the complete appearance.
// The document is unchanged until the owner starts the single history edit.
struct Replacement final {
    std::string layer_id, source_asset, raster_asset;
    LayerAppearance appearance;
    ::RasterLayer pixels;
};
} // namespace

bool Artwork::rasterize_selected_vector_masks() {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before rasterizing masks");
    try {
        if (selected_nodes_include_group()) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            const auto nodes=selected_layer_nodes();
            if (nodes.size()==1) return rasterize_group_vector_mask(nodes.front());
#endif
            return fail("Select one group or individual layers before rasterizing masks");
        }
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to inspect the selected mask");}
    const auto initial_revision = file_.revision();
    try {
        const auto selected = selected_layers();
        constexpr std::size_t maximum_pixels = 64ULL * 1024 * 1024;
        constexpr std::size_t maximum_work = 2'000'000'000ULL;
        auto prepared = prepare_vector_mask_rasterization({draft_, selected,
            std::min(maximum_pixels, history_budget_ / 8), maximum_work, history_budget_ / 2});
        if (!prepared) return fail(prepared.error());
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session = iiFileProvider::native::sha256(path_text(recovery_));
        std::size_t next_identity = 0;
        std::set<std::string> allocated, originals;
        std::vector<Replacement> replacements; replacements.reserve(prepared->size());
        for (auto& item : *prepared) {
            const auto* layer = findLayer(draft_, item.layer_id);
            if (!layer) return fail("The selected mask changed before rasterization");
            auto appearance = layerProperties(*layer).appearance;
            if (!appearance.vectorMask || appearance.vectorMask->assetId != item.source_asset)
                return fail("The selected mask changed before rasterization");
            std::string asset;
            while (next_identity < 65536) {
                auto candidate = std::string("rasterized-mask-") + session + "-" +
                                 std::to_string(file_.revision()) + "-" + std::to_string(next_identity++);
                const bool occupied_operand = std::ranges::any_of(appearance.maskStack, [&](const auto& entry) {
                    return entry.id == candidate;
                });
                if (!occupied_operand && !findAsset(draft_, candidate) && !findAudioAsset(draft_, candidate) &&
                    allocated.insert(candidate).second) { asset = std::move(candidate); break; }
            }
            if (asset.empty()) return fail("Cannot allocate a unique raster mask identity");
            item.mask.assetId = asset;
            appearance.vectorMask.reset();
            if (item.append_to_stack) {
                appearance.maskStack.push_back({asset, item.source_asset, std::move(item.mask), MaskCombineMode::Intersect});
            } else {
                appearance.rasterMask = std::move(item.mask);
            }
            originals.insert(item.source_asset);
            replacements.push_back({item.layer_id, item.source_asset, std::move(asset),
                                    std::move(appearance), std::move(item.pixels)});
        }
        return edit([&](DocumentEditor& editor) {
            for (auto& item : replacements) {
                if (!editor.insertRasterAsset(item.raster_asset, std::move(item.pixels)).ok() ||
                    !editor.setLayerAppearance(item.layer_id, std::move(item.appearance)).ok()) return false;
            }
            // Content, other masks and unselected layers may still reference
            // a source vector, so remove it only after all replacements.
            for (const auto& source : originals)
                if (findAsset(draft_, source) && assetReferences(draft_, source).empty() && !editor.removeAsset(source).ok())
                    return false;
            return true;
        });
    } catch (const std::bad_alloc&) {
        if (file_.revision() != initial_revision) return true;
        restore_draft(); bind(); return fail("Insufficient memory to rasterize vector masks");
    } catch (const std::exception& error) {
        if (file_.revision() != initial_revision) return true;
        restore_draft(); bind(); return fail(error.what());
    }
}

#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
// The selected group has one editable raster-mask slot. A detached proposal
// either retains the vector's controls or composites both existing masks;
// the owner publishes the result and history as one atomic document edit.
bool Artwork::rasterize_group_vector_mask(const std::string& id)
{
    using namespace iiSharedCanvas;
    const auto* group=draft_.relations.groups.find(id);
    if (!group || !group->vectorMask) return fail("The selected group has no vector mask");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,id);
    if (locks!=LayerLock::None) return fail("The selected group is locked");
    const auto initial_revision=file_.revision();
    try {
        const auto mask=*group->vectorMask;
        const auto* source=findVectorAsset(draft_,mask.assetId);
        if (!source) return fail("The group vector mask asset is unavailable");
        const auto publish=[&](LayerGroupMask raster) {
            auto relations=draft_.relations;auto mask_target=id;
            if (!relations.groups.setVectorMask(id,std::nullopt) || !relations.groups.setMask(id,std::move(raster)))
                return fail("Cannot replace the group vector mask");
            if (!edit([&](DocumentEditor& editor) {
                if (!editor.setSelectionLayerRelations(std::move(relations)).ok()) return false;
                return !assetReferences(draft_,mask.assetId).empty() || editor.removeAsset(mask.assetId).ok();
            },{DocumentChangeKind::properties,id})) return false;
            group_mask_edit_group_.swap(mask_target);mask_edit_layer_.clear();notify_selection();return true;
        };
        if (group->mask || mask.featherRadius!=0 || mask.outsideCoverage!=0) {
            auto prepared=prepare_group_vector_mask_rasterization({mask,*source,
                group->mask ? &*group->mask : nullptr,
                std::min<std::size_t>(64ULL*1024*1024,history_budget_/2),
                2'000'000'000ULL,history_budget_/2});
            if (!prepared) return fail(prepared.error());
            return publish(std::move(*prepared));
        }
        Document detached;detached.formatVersion=draft_.formatVersion;detached.extent=source->viewport;
        detached.assets.emplace_back(*source);
        LayerProperties properties{"group-mask-input","Group Mask"};properties.appearance.vectorMask=mask;
        detached.layers.emplace_back(StaticVectorLayer{std::move(properties),StaticSource{source->id}});
        const std::vector<std::string> ids{"group-mask-input"};
        auto prepared=prepare_vector_mask_rasterization({detached,ids,
            std::min<std::size_t>(64ULL*1024*1024,history_budget_/8),2'000'000'000ULL,history_budget_/2});
        if (!prepared || prepared->size()!=1) return fail(prepared ? "Cannot rasterize the group vector mask" : prepared.error());
        const auto& pixels=prepared->front().pixels;
        RasterMask alpha{{pixels.width,pixels.height},std::vector<std::uint8_t>(pixels.pixels.size())};
        for (std::size_t i=0;i<pixels.pixels.size();++i) alpha.alpha[i]=std::uint8_t(pixels.pixels[i]>>24);
        TiledMaskLimits limits;limits.maximumDenseBytes=std::min(limits.maximumDenseBytes,history_budget_/2);
        auto coverage=TiledMask::fromRaster({{},alpha.extent},{},alpha,0,limits);
        if (!coverage) return fail(coverage.error);
        LayerGroupMask raster; raster.coverage=std::make_shared<const TiledMask>(std::move(coverage.mask));
        raster.enabled=mask.enabled;raster.inverted=mask.inverted;raster.density=mask.density;raster.transform=mask.transform;
        return publish(std::move(raster));
    } catch (const std::bad_alloc&) {
        if (file_.revision()!=initial_revision) return true;
        restore_draft();bind();return fail("Insufficient memory to rasterize the group vector mask");
    } catch (const std::exception& error) {
        if (file_.revision()!=initial_revision) return true;
        restore_draft();bind();return fail(error.what());
    }
}
#endif
} // namespace congregation::native

#include "Artwork.h"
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
} // namespace congregation::native

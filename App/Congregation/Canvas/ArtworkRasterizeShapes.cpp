#include "Artwork.h"
#include "ShapeRasterization.h"
#include <iiFileProvider>
#include <algorithm>
#include <cmath>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// A linked mask is expressed in layer-local coordinates. Rescale its full
// affine transform when the raster pixel grid replaces the vector grid, so
// its document-space coverage remains fixed. Unlinked masks are unchanged.
bool rescale_mask(LayerMask& mask, double x, double y) noexcept {
    if (!mask.linkedToLayer) return true;
    auto& t = mask.transform;
    t.m11 *= x; t.m21 *= x; t.translationX *= x;
    t.m12 *= y; t.m22 *= y; t.translationY *= y;
    return std::isfinite(t.m11) && std::isfinite(t.m12) && std::isfinite(t.m21) &&
           std::isfinite(t.m22) && std::isfinite(t.translationX) && std::isfinite(t.translationY);
}

bool rescale_masks(LayerAppearance& appearance, double x, double y) noexcept {
    for (auto* mask : {&appearance.rasterMask, &appearance.vectorMask, &appearance.filterMask})
        if (*mask && !rescale_mask(**mask, x, y)) return false;
    for (auto& entry : appearance.maskStack)
        if (!rescale_mask(entry.mask, x, y)) return false;
    return true;
}

// A complete batch is prepared before the history transaction begins. The
// job owns its replacement pixels and preserves all unrelated layer values.
struct Replacement final {
    std::string layer_id, original_asset, replacement_asset;
    LayerProperties properties;
    ::RasterLayer pixels;
};
} // namespace

bool Artwork::rasterize_selected_shapes() {
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before rasterizing shapes");
    if (selected_nodes_include_group()) return fail("Select individual shape layers before rasterizing");
    if (layer_mask_selected()) return fail("Select the layer content before rasterizing shapes");
    try {
        const auto layers = selected_layers();
        // The app's existing history budget bounds retained pixels. The work
        // limit additionally caps synchronous curve coverage calculations.
        constexpr std::size_t maximum_pixels = 64ULL * 1024 * 1024;
        constexpr std::size_t maximum_work = 2'000'000'000ULL;
        auto planned = prepare_shape_rasterization({draft_, layers,
            std::min(maximum_pixels, history_budget_ / 8), maximum_work});
        if (!planned) return fail(planned.error());
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session = iiFileProvider::native::sha256(path_text(recovery_));
        std::size_t next_identity = 0;
        std::vector<Replacement> replacements; replacements.reserve(planned->size());
        std::set<std::string> allocated;
        for (auto& item : *planned) {
            const auto* layer = findLayer(draft_, item.layer_id);
            const auto* vector = layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
            if (!vector) return fail("The selected shape changed before rasterization");
            auto properties = vector->properties;
            auto& t = properties.transform;
            t.m11 /= item.density_x; t.m12 /= item.density_x;
            t.m21 /= item.density_y; t.m22 /= item.density_y;
            if (!rescale_masks(properties.appearance, item.density_x, item.density_y))
                return fail("The shape mask transform exceeds the supported range");
            std::string asset;
            while (next_identity < 65536) {
                auto candidate = std::string("rasterized-shape-") + session + "-" +
                                 std::to_string(file_.revision()) + "-" + std::to_string(next_identity++);
                if (!findAsset(draft_, candidate) && !findAudioAsset(draft_, candidate) &&
                    allocated.insert(candidate).second) { asset = std::move(candidate); break; }
            }
            if (asset.empty()) return fail("Cannot allocate a unique raster asset identity");
            replacements.push_back({item.layer_id, vector->content.assetId, std::move(asset),
                                    std::move(properties), std::move(item.pixels)});
        }
        std::set<std::string> originals;
        for (const auto& replacement : replacements) originals.insert(replacement.original_asset);
        return edit([&](DocumentEditor& editor) {
            for (auto& replacement : replacements) {
                if (!editor.insertRasterAsset(replacement.replacement_asset, std::move(replacement.pixels)).ok() ||
                    !editor.replaceLayer(replacement.layer_id,
                        StaticBitmapLayer{std::move(replacement.properties), StaticSource{replacement.replacement_asset}}).ok())
                    return false;
            }
            for (const auto& asset : originals)
                if (findAsset(draft_, asset) && assetReferences(draft_, asset).empty() && !editor.removeAsset(asset).ok())
                    return false;
            return true;
        });
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to rasterize shapes");
    } catch (const std::exception& error) {
        restore_draft(); bind(); return fail(error.what());
    }
}
} // namespace congregation::native

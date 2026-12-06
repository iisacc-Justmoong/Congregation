#include "Artwork.h"
#include <iiFileProvider>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <new>
#include <ranges>
#include <string>

namespace congregation::native {
using namespace iiSharedCanvas;
namespace {
// Sample a borrowed raster mask in its own pixel grid. The renderer uses the
// same luminance coefficients, alpha, inversion and density at pixel centers.
// The caller validates dimensions, transforms and finite parameters first.
double coverage(const RasterLayer& pixels, const LayerMask& mask, double x, double y)
{
    const auto& t = mask.transform;
    const double determinant = t.m11 * t.m22 - t.m12 * t.m21;
    const double dx = x - t.translationX, dy = y - t.translationY;
    const double sx = (t.m22 * dx - t.m21 * dy) / determinant;
    const double sy = (t.m11 * dy - t.m12 * dx) / determinant;
    double value = mask.outsideCoverage;
    if (std::isfinite(sx) && std::isfinite(sy) && sx >= 0 && sy >= 0 &&
        sx < pixels.width && sy < pixels.height) {
        const auto pixel = pixels.pixels[std::size_t(sy) * pixels.width + std::size_t(sx)];
        value = double(pixel >> 24) / 255;
        if (mask.channel == MaskChannel::Luminance)
            value *= (0.2126 * ((pixel >> 16) & 255) + 0.7152 * ((pixel >> 8) & 255) +
                      0.0722 * (pixel & 255)) / 255;
    }
    if (mask.inverted) value = 1 - value;
    return std::clamp(1 - mask.density + mask.density * value, 0.0, 1.0);
}

// Validate without touching a document or accessing a system resource.
bool finite_transform(const AffineTransform& t)
{
    const double determinant = t.m11 * t.m22 - t.m12 * t.m21;
    return std::isfinite(t.m11) && std::isfinite(t.m12) && std::isfinite(t.m21) &&
           std::isfinite(t.m22) && std::isfinite(t.translationX) && std::isfinite(t.translationY) &&
           std::isfinite(determinant) && determinant != 0;
}
} // namespace

// Build detached replacement pixels before entering Artwork's transaction.
// Existing shared content is copied rather than modified. The owner-thread
// transaction removes each old asset only after its last reference disappears;
// rollback and history are controlled by the existing Artwork commit boundary.
bool Artwork::apply_layer_mask()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (selected_layers().size() != 1) return fail("Select one layer before applying a mask");
    if (stroke_active()) return fail("Finish the current stroke before applying a mask");
    const auto* item = findLayer(draft_, selected_);
    if (!item || !std::holds_alternative<StaticBitmapLayer>(*item))
        return fail("Applying a mask currently requires a static bitmap layer");
    const auto& properties = layerProperties(*item);
    if (!properties.appearance.rasterMask) return fail("The selected layer has no raster mask");
    const auto& mask = *properties.appearance.rasterMask;
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Structure) || hasLayerLock(locks, LayerLock::Pixels) ||
        hasLayerLock(locks, LayerLock::Transparency)) return fail("The selected layer is locked");
    if (!mask.enabled || mask.featherRadius != 0 || properties.artboardId || !properties.motion.empty() ||
        std::ranges::any_of(properties.appearance.filters, [](const auto& filter) { return filter.enabled; }) ||
        std::ranges::any_of(properties.appearance.styles.effects, [](const auto& effect) { return effect.enabled; }))
        return fail("This mask or layer requires unsupported mask application");
    const auto* source = staticLayerSource(*item);
    const auto* bitmap = source ? findRasterAsset(draft_, source->assetId) : nullptr;
    const auto* mask_bitmap = findRasterAsset(draft_, mask.assetId);
    if (!bitmap || !mask_bitmap || !finite_transform(mask.transform) ||
        (!mask.linkedToLayer && !finite_transform(properties.transform)) ||
        !std::isfinite(mask.outsideCoverage) || mask.outsideCoverage < 0 || mask.outsideCoverage > 1 ||
        !std::isfinite(mask.density) || mask.density < 0 || mask.density > 1 ||
        (mask.channel != MaskChannel::Alpha && mask.channel != MaskChannel::Luminance))
        return fail("The layer mask data is invalid or unsupported");
    const auto valid = [](const RasterLayer& value) {
        return value.width > 0 && value.height > 0 &&
            std::uint64_t(value.width) * std::uint64_t(value.height) == value.pixels.size();
    };
    if (!valid(bitmap->pixels) || !valid(mask_bitmap->pixels)) return fail("Invalid mask or bitmap storage");
    const auto count = std::uint64_t(bitmap->pixels.width) * std::uint64_t(bitmap->pixels.height);
    if (count > 64ULL * 1024 * 1024 || count > history_budget_ / 8)
        return fail("Applying the mask exceeds the working or undo budget");
    try {
        auto pixels = bitmap->pixels;
        for (int y = 0; y < pixels.height; ++y) for (int x = 0; x < pixels.width; ++x) {
            double mx = x + .5, my = y + .5;
            if (!mask.linkedToLayer) {
                const auto& t = properties.transform;
                const double wx = t.m11 * mx + t.m21 * my + t.translationX;
                my = t.m12 * mx + t.m22 * my + t.translationY; mx = wx;
            }
            if (!std::isfinite(mx) || !std::isfinite(my))
                return fail("The mask coordinate is outside the supported domain");
            auto& pixel = pixels.pixels[std::size_t(y) * pixels.width + x];
            const auto alpha = std::uint32_t(std::lround((pixel >> 24) * coverage(mask_bitmap->pixels, mask, mx, my)));
            pixel = (pixel & 0x00ffffffU) | (alpha << 24);
        }
        // Each Artwork owns a separately generated recovery path. Its hash
        // and current revision distinguish concurrent sessions and later edits
        // without exposing the path or reading a system resource.
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto session_identity = iiFileProvider::native::sha256(path_text(recovery_));
        std::string replacement;
        for (std::size_t index = 1; index <= 65536; ++index) {
            auto candidate = std::string("mask-applied-") + session_identity + "-" +
                             std::to_string(file_.revision()) + "-" + std::to_string(index);
            if (!findAsset(draft_, candidate) && !findAudioAsset(draft_, candidate)) {
                replacement = std::move(candidate); break;
            }
        }
        if (replacement.empty()) return fail("Cannot allocate a unique bitmap identity");
        const auto key = selected_, old_content = source->assetId, old_mask = mask.assetId;
        auto appearance = properties.appearance; appearance.rasterMask.reset();
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(replacement, std::move(pixels)).ok() ||
                !editor.setStaticSource(key, replacement).ok() ||
                !editor.setLayerAppearance(key, std::move(appearance)).ok()) return false;
            if (findAsset(draft_, old_content) && assetReferences(draft_, old_content).empty() &&
                !editor.removeAsset(old_content).ok()) return false;
            return old_mask == old_content || !findAsset(draft_, old_mask) ||
                   !assetReferences(draft_, old_mask).empty() || editor.removeAsset(old_mask).ok();
        }, {DocumentChangeKind::properties, key});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to apply the layer mask");
    }
}
} // namespace congregation::native

#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <iiFileProvider>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Express a document-space translation in its owning artboard's coordinates.
// The caller owns both inputs; singular or nonfinite mappings are rejected
// before the document transaction begins.
std::optional<AffineTransform> board_relative_translation(Point origin, const Artboard* board) noexcept
{
    AffineTransform base;
    if (board && board->geometry) base = board->geometry->transform;
    else if (board) { base.translationX = board->region.origin.x; base.translationY = board->region.origin.y; }
    const auto determinant = base.m11 * base.m22 - base.m12 * base.m21;
    if (!std::isfinite(determinant) || determinant == 0) return {};
    const auto x = origin.x - base.translationX, y = origin.y - base.translationY;
    AffineTransform result{base.m22 / determinant, -base.m12 / determinant,
                           -base.m21 / determinant, base.m11 / determinant,
                           (base.m22 * x - base.m21 * y) / determinant,
                           (-base.m12 * x + base.m11 * y) / determinant};
    if (!std::isfinite(result.m11) || !std::isfinite(result.m12) ||
        !std::isfinite(result.m21) || !std::isfinite(result.m22) ||
        !std::isfinite(result.translationX) || !std::isfinite(result.translationY)) return {};
    return result;
}
}

// Publish owned clipboard pixels and an optional copy of the current
// selection in a single edit. The caller serializes access to this Artwork;
// no clipboard, global state or external process is accessed here. A failed
// validation or transaction restores the preceding document and selection.
bool Artwork::paste_special_pixels(::RasterLayer pixels, std::string name, Point position,
                                   PasteSpecialMode mode)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before pasting");
    if (mode != PasteSpecialMode::in_place && mode != PasteSpecialMode::into_selection &&
        mode != PasteSpecialMode::outside_selection) return fail("Unknown paste operation");
    if (pixels.width <= 0 || pixels.height <= 0 || !std::isfinite(position.x) || !std::isfinite(position.y) ||
        position.x < std::numeric_limits<std::int32_t>::min() ||
        position.y < std::numeric_limits<std::int32_t>::min() ||
        position.x + pixels.width > double(std::numeric_limits<std::int32_t>::max()) + 1 ||
        position.y + pixels.height > double(std::numeric_limits<std::int32_t>::max()) + 1)
        return fail("The pasted image or its destination is invalid");
    const auto count = std::uint64_t(pixels.width) * std::uint64_t(pixels.height);
    if (count != pixels.pixels.size()) return fail("The pasted image storage is invalid");
    const bool masked = mode != PasteSpecialMode::in_place;
    if (masked && !selection_) return fail("Select pixels before pasting into or outside a selection");
    const auto region = active_canvas_region();
    if (region.extent.width <= 0 || region.extent.height <= 0) return fail("The destination canvas is invalid");
    if (masked && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                   (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                   (!selection_->dense && !selection_->tiled)))
        return fail("The selection no longer matches the canvas");
    const auto mask_count = masked ? std::uint64_t(region.extent.width) * std::uint64_t(region.extent.height) : 0;
    if (count > 64ULL * 1024 * 1024 || mask_count > 64ULL * 1024 * 1024 ||
        count + mask_count > history_budget_ / (2 * sizeof(std::uint32_t)))
        return fail("The pasted layer exceeds the working or undo budget");

    const auto previous = selected_;
    try {
        std::optional<::RasterLayer> coverage;
        if (masked) {
            coverage = makeRasterLayer(region.extent.width, region.extent.height, 0xff000000U);
            for (int y = 0; y < region.extent.height; ++y) for (int x = 0; x < region.extent.width; ++x) {
                const auto selected = unsigned(selection_coverage(double(region.origin.x) + x + .5,
                                                                   double(region.origin.y) + y + .5));
                const auto value = mode == PasteSpecialMode::outside_selection ? 255U - selected : selected;
                coverage->pixels[std::size_t(y) * region.extent.width + x] =
                    0xff000000U | (value << 16) | (value << 8) | value;
            }
        }
        if (recovery_.empty()) return fail("The working session has no identity");
        const auto identity = iiFileProvider::native::sha256(path_text(recovery_));
        std::string content_id, mask_id, layer_id;
        for (std::size_t index = 1; index <= 65536; ++index) {
            const auto prefix = std::string("paste-special-") + identity + "-" +
                                std::to_string(file_.revision()) + "-" + std::to_string(index);
            const auto content = prefix + "-content", mask = prefix + "-mask", layer = prefix + "-layer";
            if (!findAsset(draft_, content) && !findAudioAsset(draft_, content) &&
                !findAsset(draft_, mask) && !findAudioAsset(draft_, mask) &&
                !findLayer(draft_, layer) && !findAudioTrack(draft_, layer)) {
                content_id = content; mask_id = mask; layer_id = layer; break;
            }
        }
        if (content_id.empty()) return fail("Cannot allocate unique pasted-layer identities");
        const auto* current = findLayer(draft_, selected_);
        const auto board_id = current ? layerProperties(*current).artboardId : std::optional<std::string>{};
        const auto* board = board_id ? findArtboard(draft_, *board_id) : nullptr;
        if (board_id && !board) return fail("The destination canvas is unavailable");
        const auto layer_transform = board_relative_translation(position, board);
        const auto mask_transform = board_relative_translation({double(region.origin.x), double(region.origin.y)}, board);
        if (!layer_transform || (masked && !mask_transform)) return fail("The destination canvas transform is invalid");
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        std::shared_ptr<const NativeRasterColor> nativeColor;
        if (draft_.colorEncoding) {
            auto converted=prepare_native_color_source(*draft_.colorEncoding,content_id,pixels,history_budget_);
            if (!converted) return fail(converted.error());
            pixels=std::move(converted->pixels);nativeColor=std::move(converted->nativeColor);
        }
#endif
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(content_id, std::move(pixels)).ok()) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (nativeColor) {
                auto* inserted=findRasterAsset(draft_,content_id);
                if (!inserted) return false;
                inserted->nativeColor=std::move(nativeColor);
            }
#endif
            if (coverage && !editor.insertRasterAsset(mask_id, std::move(*coverage)).ok()) return false;
            LayerProperties properties{layer_id, name.empty() ? "Pasted image" : std::move(name)};
            properties.transform = *layer_transform;
            if (masked) {
                LayerMask mask;
                mask.assetId = mask_id;
                // The destination selection stays in canvas coordinates when
                // the pasted source is moved independently with the Move tool.
                mask.linkedToLayer = false;
                mask.outsideCoverage = mode == PasteSpecialMode::outside_selection ? 1 : 0;
                mask.transform = *mask_transform;
                properties.appearance.rasterMask = std::move(mask);
            }
            if (board) {
                properties.artboardId = board->id;
            }
            if (!editor.insertLayer(StaticBitmapLayer{std::move(properties), StaticSource{content_id}}).ok()) return false;
            selected_ = layer_id;
            return true;
        });
    } catch (const std::bad_alloc&) {
        restore_draft();
        selected_ = previous;
        bind();
        return fail("Insufficient memory to paste the image");
    }
}
} // namespace congregation::native

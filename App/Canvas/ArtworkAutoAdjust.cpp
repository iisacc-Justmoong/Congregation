#include "Artwork.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <iiGraphicAdjust>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;

// All buffers and analysis results are detached until the owner's existing
// file/history transaction publishes the selected frame. The selected mask
// and source remain borrowed only during this serialized owner-thread call.
bool Artwork::auto_adjust(AutoAdjustment operation, FrameIndex frame)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before automatic adjustment");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (operation != AutoAdjustment::tone && operation != AutoAdjustment::contrast && operation != AutoAdjustment::color)
        return fail("Unknown automatic adjustment");
    if (group_mask_selected())
        return apply_group_mask_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,std::nullopt,std::nullopt,operation);
    if (selected_nodes_include_group()) return fail("Select an individual layer before automatic adjustment");
    if (layer_mask_selected())
        return apply_mask_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,std::nullopt,std::nullopt,operation);
    const auto* selected = findLayer(draft_, selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                      !std::holds_alternative<DynamicBitmapLayer>(*selected)
#if CONGREGATION_LAYER_SLICE_API
                      && !std::holds_alternative<VideoLayer>(*selected)
#endif
                      ))
        return fail("Select an editable bitmap layer");
    const auto& properties = layerProperties(*selected);
    const auto locks = draft_.relations.locks.effective(draft_, properties.id);
    if (hasLayerLock(locks, LayerLock::Pixels) || hasLayerLock(locks, LayerLock::Structure))
        return fail("The selected layer is locked");
    auto group = draft_.relations.groups.groupOf(properties.id);
    std::size_t depth = 0;
    while (!group.empty()) {
        if (++depth > draft_.relations.groups.groups().size()) return fail("Invalid layer group");
        const auto* parent = draft_.relations.groups.find(group);
        if (!parent || !parent->visible) return fail("The selected layer group is hidden");
        group = parent->parentId;
    }
    const auto sample = sampleLayerAt(draft_, *selected, frame);
    const auto& t = sample.transform;
    const auto determinant = t.m11 * t.m22 - t.m12 * t.m21;
    if (!sample.visible || !std::isfinite(determinant) || determinant == 0 ||
        !std::isfinite(t.translationX) || !std::isfinite(t.translationY))
        return fail("The selected layer is hidden or has a degenerate transform");
    const auto* asset = resolveAssetAt(draft_, *selected, frame);
#if CONGREGATION_LAYER_SLICE_API
    const auto* video=std::get_if<VideoLayer>(selected);const bool videoTarget=video!=nullptr;
    const auto* bitmap=video ? videoFrameOverrideAt(draft_,*video,frame) : asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* pixels=video ? resolveVideoFrameAt(draft_,*video,frame) : bitmap ? &bitmap->pixels : nullptr;
#else
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const auto* pixels=bitmap ? &bitmap->pixels : nullptr;
#endif
    if (!pixels || (bitmap && (bitmap->scene3D || bitmap->nativeMask)))
        return fail("Automatic adjustment requires a dense raster frame");
    const auto& original = *pixels;
    constexpr std::uint64_t maximum_pixels = 4ULL * 1024 * 1024;
    if (original.width <= 0 || original.height <= 0 ||
        std::uint64_t(original.width) * std::uint64_t(original.height) > maximum_pixels ||
        original.pixels.size() != std::uint64_t(original.width) * std::uint64_t(original.height))
        return fail("Automatic adjustment exceeds the working budget");
    const auto canvas = active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled)))
        return fail("Selection no longer matches the canvas");
    bool publication_started = false;
    try {
        std::vector<std::uint8_t> coverage(original.pixels.size(), 255);
        for (int y = 0; y < original.height; ++y) for (int x = 0; x < original.width; ++x) {
            const auto index = std::size_t(y) * original.width + x;
            if (selection_) {
                const auto wx = t.m11 * (x + .5) + t.m21 * (y + .5) + t.translationX;
                const auto wy = t.m12 * (x + .5) + t.m22 * (y + .5) + t.translationY;
                coverage[index] = std::isfinite(wx) && std::isfinite(wy) &&
                    wx >= canvas.origin.x && wy >= canvas.origin.y &&
                    wx < double(canvas.origin.x) + canvas.extent.width &&
                    wy < double(canvas.origin.y) + canvas.extent.height ? selection_coverage(wx, wy) : 0;
            }
        }
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (bitmap && bitmap->nativeColor) {
            if (!draft_.colorEncoding) return fail("The native automatic adjustment has no working color encoding");
            if (coverage.size()>=history_budget_) return fail("The native automatic adjustment exceeds its working budget");
            const auto nativeOperation=operation==AutoAdjustment::tone ? NativeAutomaticAdjustment::Tone :
                operation==AutoAdjustment::contrast ? NativeAutomaticAdjustment::Contrast : NativeAutomaticAdjustment::Color;
            auto prepared=prepare_native_automatic_adjustment(*draft_.colorEncoding,*bitmap,bitmap->id,coverage,
                                                              nativeOperation,history_budget_-coverage.size());
            if (!prepared) return fail(prepared.error());
            if (!prepared->nativeColor) return fail("The native automatic adjustment returned no channels");
            if (prepared->nativeColor->samples==bitmap->nativeColor->samples) {error_.clear();return true;}
            publication_started=true;
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
                if (videoTarget) return replace_video_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                                                   std::move(prepared->nativeColor));
#endif
                return replace_frame_bitmap(editor,frame,std::move(prepared->pixels),replacement,
                                            std::move(prepared->nativeColor));
            },{DocumentChangeKind::pixels,selected_,{},frame});
        }
#endif
        auto input = iiGraphicAdjust::fromArgb32(original.width, original.height, original.pixels);
        if (!input) return fail(std::string(input.error().message));
        for (std::size_t index=0;index<coverage.size();++index)
            if (!coverage[index]) input->pixels[index].a=0;
        // Photoshop's default black and white clipping are 0.1 percent each.
        const iiGraphicAdjust::AutoToneOptions options{.blackClip = .001, .whiteClip = .001};
        auto adjusted = operation == AutoAdjustment::tone ? iiGraphicAdjust::autoLevels(input->view(), options) :
                        operation == AutoAdjustment::contrast ? iiGraphicAdjust::autoContrast(input->view(), options) :
                                                               iiGraphicAdjust::autoColor(input->view(), options);
        if (!adjusted) return fail(std::string(adjusted.error().message));
        auto converted = iiGraphicAdjust::toArgb32(adjusted->view());
        if (!converted) return fail(std::string(converted.error().message));
        auto output = original;
        const auto mix = [](unsigned before, unsigned after, unsigned amount) {
            return (before * (255U - amount) + after * amount + 127U) / 255U;
        };
        for (std::size_t i = 0; i < output.pixels.size(); ++i) {
            const auto before = original.pixels[i];
            if (!coverage[i] || (before >> 24) == 0) continue;
            const auto after = (*converted)[i];
            output.pixels[i] = (before & 0xff000000U) |
                (mix((before >> 16) & 255U, (after >> 16) & 255U, coverage[i]) << 16) |
                (mix((before >> 8) & 255U, (after >> 8) & 255U, coverage[i]) << 8) |
                mix(before & 255U, after & 255U, coverage[i]);
        }
        if (output.pixels == original.pixels) { error_.clear(); return true; }
        publication_started = true;
        return edit([&](DocumentEditor& editor) {
            std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
            if (videoTarget) return replace_video_frame_bitmap(editor,frame,std::move(output),replacement);
#endif
            return replace_frame_bitmap(editor, frame, std::move(output), replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, frame});
    } catch (const std::bad_alloc&) {
        if (publication_started) {
            restore_draft();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        }
        return fail("Insufficient memory for automatic adjustment");
    } catch (const std::exception& exception) {
        if (publication_started) { restore_draft(); bind(); }
        return fail(exception.what());
    }
}
} // namespace congregation::native

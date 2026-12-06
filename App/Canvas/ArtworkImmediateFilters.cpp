#include "Artwork.h"
#include <iiGraphicAdjust>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace congregation::native {
using namespace iiSharedCanvas;

namespace {
// Dispatch is pure over the caller-owned image; the returned image owns its
// pixels and never observes document state or performs file I/O.
[[nodiscard]] iiGraphicAdjust::Result<iiGraphicAdjust::Image> evaluate_filter(
    ImmediateRasterFilter operation, iiGraphicAdjust::ImageView image)
{
    using F = ImmediateRasterFilter;
    switch (operation) {
    case F::sharpen: return iiGraphicAdjust::filterSharpen(image);
    case F::sharpen_more: return iiGraphicAdjust::sharpenMore(image);
    case F::sharpen_edges: return iiGraphicAdjust::sharpenEdges(image);
    case F::average: return iiGraphicAdjust::average(image);
    case F::blur: return iiGraphicAdjust::blur(image);
    case F::blur_more: return iiGraphicAdjust::blurMore(image);
    case F::despeckle: return iiGraphicAdjust::despeckle(image);
    case F::facet: return iiGraphicAdjust::facet(image);
    case F::fragment: return iiGraphicAdjust::fragment(image);
    case F::find_edges: return iiGraphicAdjust::findEdges(image);
    case F::solarize: return iiGraphicAdjust::solarize(image);
    case F::ntsc_colors: return iiGraphicAdjust::ntscColors(image);
    case F::invert: return iiGraphicAdjust::invert(image);
    case F::desaturate: return iiGraphicAdjust::desaturate(image);
    case F::remove_black_matte:
    case F::remove_white_matte: {
        // The SDK unmixes in linear sRGB. The source alpha is the subject
        // coverage; hidden RGB and fully opaque pixels remain untouched.
        const float matte = operation == F::remove_white_matte ? 1.0F : 0.0F;
        iiGraphicAdjust::Image background{image.width, image.height,
            std::vector<iiGraphicAdjust::Rgba>(image.pixels.size(), {matte, matte, matte, 1.0F})};
        iiGraphicAdjust::Mask coverage{image.width, image.height, {}};
        coverage.coverage.reserve(image.pixels.size());
        for (const auto& pixel : image.pixels) coverage.coverage.push_back(pixel.a);
        const iiGraphicAdjust::objects::ColorDecontaminationPass pass{.amount = 1, .minimumCoverage = 1.0 / 255.0};
        return pass.execute(image, background.view(), coverage.view());
    }
    }
    return std::unexpected(iiGraphicAdjust::Error{iiGraphicAdjust::ErrorCode::InvalidParameter, "Unknown filter"});
}
[[nodiscard]] bool valid_filter(ImmediateRasterFilter operation) noexcept {
    using F = ImmediateRasterFilter;
    switch (operation) {
    case F::sharpen: case F::sharpen_more: case F::sharpen_edges: case F::average:
    case F::blur: case F::blur_more: case F::despeckle: case F::facet:
    case F::fragment: case F::find_edges: case F::solarize: case F::ntsc_colors:
    case F::remove_black_matte: case F::remove_white_matte: case F::invert: case F::desaturate: return true;
    }
    return false;
}

// Blend straight-alpha pixels in premultiplied space. A zero-alpha result
// retains the original hidden color, and an alpha lock retains the source
// coverage. This pure helper owns no image, document, or external state.
[[nodiscard]] std::uint32_t blend_filter_pixel(std::uint32_t before, std::uint32_t after,
                                                unsigned amount, bool alpha_locked) noexcept {
    if (!amount) return before;
    const unsigned original_alpha = before >> 24;
    const unsigned filtered_alpha = alpha_locked ? original_alpha : after >> 24;
    const unsigned alpha_mass = original_alpha * (255U - amount) + filtered_alpha * amount;
    const unsigned alpha = (alpha_mass + 127U) / 255U;
    if (!alpha) return before & 0x00ffffffU;
    const auto channel = [&](unsigned shift) {
        const unsigned original_channel = (before >> shift) & 255U;
        const unsigned filtered_channel = (after >> shift) & 255U;
        const unsigned weighted = original_channel * original_alpha * (255U - amount) +
                                  filtered_channel * filtered_alpha * amount;
        return (weighted + alpha_mass / 2U) / alpha_mass;
    };
    return (alpha << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0);
}
} // namespace

// Keep the established sharpening entry point while sharing the same detached
// raster transaction and ownership rules with all immediate filters.
bool Artwork::sharpen(SharpenFilter operation, FrameIndex frame)
{
    switch (operation) {
    case SharpenFilter::sharpen: return apply_immediate_filter(ImmediateRasterFilter::sharpen, frame);
    case SharpenFilter::more: return apply_immediate_filter(ImmediateRasterFilter::sharpen_more, frame);
    case SharpenFilter::edges: return apply_immediate_filter(ImmediateRasterFilter::sharpen_edges, frame);
    }
    return fail("Unknown immediate sharpening");
}

// All buffers are detached until the owner publishes one file/history edit.
// Selection and document lifetimes are owned and serialized by the caller.
bool Artwork::render_clouds(const CloudRenderRequest& request, FrameIndex frame)
{
    if (request.kind != CloudRenderKind::clouds && request.kind != CloudRenderKind::difference_clouds)
        return fail("Unknown cloud rendering operation");
    return apply_filter_transaction(ImmediateRasterFilter::average, frame, &request);
}

bool Artwork::apply_immediate_filter(ImmediateRasterFilter operation, FrameIndex frame)
{
    return apply_filter_transaction(operation, frame, nullptr);
}

bool Artwork::defringe_layer(std::size_t width, FrameIndex frame)
{
    if (!width || width>255) return fail("Enter a defringe width from 1 to 255 pixels");
    return apply_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,width);
}

bool Artwork::equalize_image(EqualizeTarget target, FrameIndex frame)
{
    if (target != EqualizeTarget::selected_area && target != EqualizeTarget::entire_layer)
        return fail("Unknown Equalize target");
    return apply_filter_transaction(ImmediateRasterFilter::average,frame,nullptr,std::nullopt,target);
}

bool Artwork::apply_filter_transaction(ImmediateRasterFilter operation, FrameIndex frame,
                                       const CloudRenderRequest* clouds,
                                       std::optional<std::size_t> defringe_width,
                                       std::optional<EqualizeTarget> equalize_target)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before applying a filter");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (layer_mask_selected()) return fail("Immediate filters on a layer mask are not available");
    if (multi_selection_anchor_ == selected_ && multi_selected_layers_.size() > 1)
        return fail("Select one raster layer for the filter");
    if (!clouds && !valid_filter(operation)) return fail("Unknown immediate filter");
    const auto* selected = findLayer(draft_, selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                      !std::holds_alternative<DynamicBitmapLayer>(*selected)))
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
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) return fail("The filter requires a dense raster frame");
    const auto& original = bitmap->pixels;
    if (original.width <= 0 || original.height <= 0 ||
        original.pixels.size() != std::uint64_t(original.width) * std::uint64_t(original.height))
        return fail("The selected raster has invalid dimensions");
    // These SDK operations need a whole-frame input so cloud frequency and
    // position do not restart at tile or selection boundaries. Bound the two
    // RGBA images plus the converted result before allocating any of them.
    constexpr std::size_t cloud_sdk_budget = 384U * 1024U * 1024U;
    constexpr std::size_t cloud_sdk_bytes_per_pixel = 2 * sizeof(iiGraphicAdjust::Rgba) + sizeof(std::uint32_t);
    if (clouds && original.pixels.size() > cloud_sdk_budget / cloud_sdk_bytes_per_pixel)
        return fail("The selected raster exceeds the cloud render memory budget");
    // Equalize needs one image-wide distribution. Bound all temporary pixel
    // representations before allocation rather than silently using tile-local
    // histograms or consulting a process-global memory limit.
    constexpr std::size_t equalize_bytes_per_pixel = 2*sizeof(iiGraphicAdjust::Rgba) +
                                                     sizeof(float) + 2*sizeof(std::uint32_t);
    if (equalize_target && original.pixels.size() > cloud_sdk_budget/equalize_bytes_per_pixel)
        return fail("The selected raster exceeds the Equalize memory budget");
    // The document owner already supplies this history budget. Use the same
    // maximum raster-pixel count for the detached SDK operation rather than
    // reading machine memory or retaining an implicit process-wide quota.
    const auto defringe_maximum_pixels=history_budget_/sizeof(std::uint32_t);
    if (defringe_width && (!defringe_maximum_pixels || original.pixels.size()>defringe_maximum_pixels))
        return fail("The selected raster exceeds the defringe work limit");
    const auto canvas = active_canvas_region();
    if (selection_ && ((selection_->dense && selection_->dense->extent != draft_.extent) ||
                       (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_), draft_.extent}) ||
                       (!selection_->dense && !selection_->tiled)))
        return fail("Selection no longer matches the canvas");
    bool publication_started = false;
    try {
        auto output = original;
        const bool alpha_locked = hasLayerLock(locks, LayerLock::Transparency) ||
                                  (!clouds && operation == ImmediateRasterFilter::average);
        const auto width = std::size_t(original.width), height = std::size_t(original.height);
        const auto coverage_at = [&](std::size_t x, std::size_t y) -> unsigned {
            if (!selection_) return 255;
            const auto wx = t.m11 * (double(x) + .5) + t.m21 * (double(y) + .5) + t.translationX;
            const auto wy = t.m12 * (double(x) + .5) + t.m22 * (double(y) + .5) + t.translationY;
            return std::isfinite(wx) && std::isfinite(wy) &&
                wx >= canvas.origin.x && wy >= canvas.origin.y &&
                wx < double(canvas.origin.x) + canvas.extent.width &&
                wy < double(canvas.origin.y) + canvas.extent.height ? selection_coverage(wx, wy) : 0;
        };
        if (equalize_target) {
            auto input=iiGraphicAdjust::fromArgb32(width,height,original.pixels);
            if (!input) return fail(std::string(input.error().message));
            iiGraphicAdjust::Mask samples{width,height,std::vector<float>(width*height)};
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x)
                samples.coverage[y*width+x]=float(coverage_at(x,y))/255.0F;
            const iiGraphicAdjust::objects::EqualizeSelectionPass pass;
            auto filtered=pass.execute(input->view(),samples.view());
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted=iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
                const auto i=y*width+x;
                const auto coverage=*equalize_target==EqualizeTarget::entire_layer ? 255U : coverage_at(x,y);
                output.pixels[i]=blend_filter_pixel(original.pixels[i],(*converted)[i],coverage,true);
            }
        } else if (defringe_width) {
            // Defringe uses connected components over the whole frame; a
            // per-tile invocation could choose a different interior donor at
            // tile boundaries. Selection coverage is applied only afterwards.
            auto input=iiGraphicAdjust::fromArgb32(width,height,original.pixels);
            if (!input) return fail(std::string(input.error().message));
            const iiGraphicAdjust::objects::DefringePass pass{*defringe_width,defringe_maximum_pixels};
            auto filtered=pass.execute(input->view());
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted=iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y=0;y<height;++y) for (std::size_t x=0;x<width;++x) {
                const auto i=y*width+x;
                output.pixels[i]=blend_filter_pixel(original.pixels[i],(*converted)[i],coverage_at(x,y),true);
            }
        } else if (clouds) {
            const auto rgba = [](std::uint32_t value) -> iiGraphicAdjust::Rgba {
                constexpr float scale = 1.0F / 255.0F;
                return {float((value >> 16) & 255U) * scale, float((value >> 8) & 255U) * scale,
                        float(value & 255U) * scale, float(value >> 24) * scale};
            };
            const iiGraphicAdjust::CloudsOptions options{rgba(clouds->foreground_argb),
                                                         rgba(clouds->background_argb), clouds->seed};
            auto input = iiGraphicAdjust::fromArgb32(width, height, original.pixels);
            if (!input) return fail(std::string(input.error().message));
            auto filtered = clouds->kind == CloudRenderKind::clouds
                ? iiGraphicAdjust::clouds(input->view(), options)
                : iiGraphicAdjust::differenceClouds(input->view(), options);
            if (!filtered) return fail(std::string(filtered.error().message));
            auto converted = iiGraphicAdjust::toArgb32(filtered->view());
            if (!converted) return fail(std::string(converted.error().message));
            for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                const auto i = y * width + x;
                output.pixels[i] = blend_filter_pixel(original.pixels[i], (*converted)[i],
                                                       coverage_at(x, y), alpha_locked);
            }
        } else if (operation == ImmediateRasterFilter::average) {
            // Average is global rather than neighborhood-local. Accumulate
            // selected premultiplied color without materializing another frame.
            std::array<long double, 3> sums{};
            long double mass = 0;
            for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                const auto pixel = original.pixels[y * width + x];
                const auto weight = (pixel >> 24) * coverage_at(x, y);
                mass += weight;
                for (unsigned c = 0; c < 3; ++c) sums[c] += ((pixel >> (16U - 8U * c)) & 255U) * weight;
            }
            if (mass > 0) {
                const auto red = std::uint32_t(std::lround(sums[0] / mass));
                const auto green = std::uint32_t(std::lround(sums[1] / mass));
                const auto blue = std::uint32_t(std::lround(sums[2] / mass));
                const auto color = (red << 16) | (green << 8) | blue;
                for (std::size_t y = 0; y < height; ++y) for (std::size_t x = 0; x < width; ++x) {
                    const auto i = y * width + x;
                    const auto before = original.pixels[i];
                    output.pixels[i] = blend_filter_pixel(before, (before & 0xff000000U) | color,
                                                           coverage_at(x, y), true);
                }
            }
        } else {
            // The SDK's fixed immediate recipes have support no larger than
            // five pixels (Blur More's Gaussian radius). Each detached tile
            // includes that halo, and only its core is published. Seam tests
            // compare every recipe against an unpartitioned SDK calculation.
            constexpr std::size_t tile_edge = 512, halo = 5;
            for (std::size_t y0 = 0; y0 < height; y0 += tile_edge) {
                const auto y1 = std::min(height, y0 + tile_edge);
                for (std::size_t x0 = 0; x0 < width; x0 += tile_edge) {
                    const auto x1 = std::min(width, x0 + tile_edge);
                    bool selected_tile = !selection_;
                    for (auto y = y0; selection_ && !selected_tile && y < y1; ++y)
                        for (auto x = x0; !selected_tile && x < x1; ++x)
                            selected_tile = coverage_at(x, y) != 0;
                    if (!selected_tile) continue;
                    const auto left = x0 > halo ? x0 - halo : 0;
                    const auto top = y0 > halo ? y0 - halo : 0;
                    const auto right = std::min(width, x1 + halo);
                    const auto bottom = std::min(height, y1 + halo);
                    const auto tile_width = right - left, tile_height = bottom - top;
                    std::vector<std::uint32_t> tile(tile_width * tile_height);
                    for (std::size_t y = top; y < bottom; ++y)
                        std::copy_n(original.pixels.begin() + y * width + left, tile_width,
                                    tile.begin() + (y - top) * tile_width);
                    auto input = iiGraphicAdjust::fromArgb32(tile_width, tile_height, tile);
                    if (!input) return fail(std::string(input.error().message));
                    auto adjusted = evaluate_filter(operation, input->view());
                    if (!adjusted) return fail(std::string(adjusted.error().message));
                    auto converted = iiGraphicAdjust::toArgb32(adjusted->view());
                    if (!converted) return fail(std::string(converted.error().message));
                    for (auto y = y0; y < y1; ++y) for (auto x = x0; x < x1; ++x) {
                        const auto i = y * width + x, local = (y - top) * tile_width + x - left;
                        output.pixels[i] = blend_filter_pixel(original.pixels[i], (*converted)[local],
                                                               coverage_at(x, y), alpha_locked);
                    }
                }
            }
        }
        if (output.pixels == original.pixels) { error_.clear(); return true; }
        publication_started = true;
        return edit([&](DocumentEditor& editor) {
            std::string replacement;
            return replace_frame_bitmap(editor, frame, std::move(output), replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, frame});
    } catch (const std::bad_alloc&) {
        if (publication_started) {
            restore_draft();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        }
        return fail("Insufficient memory for the filter");
    } catch (const std::exception& exception) {
        if (publication_started) { restore_draft(); bind(); }
        return fail(exception.what());
    }
}
} // namespace congregation::native

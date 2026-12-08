#include "CanvasView.h"
#if CONGREGATION_LAYER_SLICE_API
#include "GuidePlan.h"
#endif
#include "Timeline/DocumentFrame.h"
#include "VideoCachePolicy.h"
#include "RulerGeometry.h"
#include "CanvasPointerDrawing.h"
#include "LayerContentGeometry.h"
#include "LayerContentBounds.h"
#include "TextRasterization.h"
#include "PeriodicCanvas.h"
#if CONGREGATION_LAYER_SLICE_API
#include "LayerSliceBudget.h"
#include "LayerSliceOverlay.h"
#include "WorkPathOverlay.h"
#include "SnapSliceTargets.h"
#endif
#include "Shared/Style.h"
#include "Shared/EditorLayout.h"
#include "Tools/ToolSettings.h"
#include <iiGUI>
#include <iiSDKCore>
#include <algorithm>
#include <set>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <numbers>
#include <new>

namespace congregation::native
{
using namespace iiSharedCanvas;
namespace
{
using ProfileClock = std::chrono::steady_clock;
// Only shape and marquee endpoints use point snapping. Brush, gradient and
// viewport gestures must keep their existing input semantics.
bool snap_point_tool(std::string_view tool) noexcept
{
    return tool == "rect-marquee" || tool == "ellipse-marquee" || tool == "rectangle" ||
           tool == "ellipse" || tool == "polygon" || tool == "line";
}
std::uint64_t profile_elapsed(ProfileClock::time_point started) noexcept
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(ProfileClock::now() - started).count());
}
std::uint64_t profile_timestamp(ProfileClock::time_point time) noexcept
{
    const auto value = std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch()).count();
    return value > 0 ? std::uint64_t(value) : 0;
}
bool stroke_profiling_enabled() noexcept
{
    const auto *value = std::getenv("CONGREGATION_PAINT_PROFILE");
    return value && value[0] == '1' && value[1] == '\0';
}
void report_stroke_profile(const StrokeProfileReport& report) noexcept
{
    if (!report.recorded) return;
    const auto u = [](std::uint64_t value) { return static_cast<unsigned long long>(value); };
    std::fprintf(stderr,
        "CONGREGATION_PAINT_PROFILE ok=%d moves=%llu renders=%llu begin_us=%llu "
        "move_p50_upper_us=%llu move_p95_upper_us=%llu move_p99_upper_us=%llu move_max_us=%llu "
        "render_p50_upper_us=%llu render_p95_upper_us=%llu render_p99_upper_us=%llu render_max_us=%llu "
        "finish_us=%llu max_input_gap_us=%llu composed_tiles=%llu converted_pixels=%llu "
        "composite_total_us=%llu composite_p50_upper_us=%llu composite_p95_upper_us=%llu composite_p99_upper_us=%llu composite_max_us=%llu "
        "conversion_total_us=%llu conversion_p50_upper_us=%llu conversion_p95_upper_us=%llu conversion_p99_upper_us=%llu conversion_max_us=%llu "
        "widget_publish_total_us=%llu widget_publish_p50_upper_us=%llu widget_publish_p95_upper_us=%llu widget_publish_p99_upper_us=%llu widget_publish_max_us=%llu "
        "profiled_inputs=%llu projected_dabs=%llu projected_samples=%llu "
        "projection_total_us=%llu projection_p50_upper_us=%llu projection_p95_upper_us=%llu projection_p99_upper_us=%llu projection_max_us=%llu "
        "tile_update_total_us=%llu tile_update_p50_upper_us=%llu tile_update_p95_upper_us=%llu tile_update_p99_upper_us=%llu tile_update_max_us=%llu "
        "queued_frames=%llu queue_delay_total_us=%llu queue_delay_p50_upper_us=%llu queue_delay_p95_upper_us=%llu queue_delay_p99_upper_us=%llu queue_delay_max_us=%llu superseded_publications=%llu pending_presentation=%d\n",
        report.succeeded ? 1 : 0, u(report.moves), u(report.renders), u(report.begin_us),
        u(report.move_p50_upper_us), u(report.move_p95_upper_us), u(report.move_p99_upper_us), u(report.move_max_us),
        u(report.render_p50_upper_us), u(report.render_p95_upper_us), u(report.render_p99_upper_us), u(report.render_max_us),
        u(report.finish_us), u(report.max_input_gap_us), u(report.composed_tiles), u(report.converted_pixels),
        u(report.composition.total_us), u(report.composition.p50_upper_us), u(report.composition.p95_upper_us),
        u(report.composition.p99_upper_us), u(report.composition.maximum_us),
        u(report.conversion.total_us), u(report.conversion.p50_upper_us), u(report.conversion.p95_upper_us),
        u(report.conversion.p99_upper_us), u(report.conversion.maximum_us),
        u(report.widget_publish.total_us), u(report.widget_publish.p50_upper_us), u(report.widget_publish.p95_upper_us),
        u(report.widget_publish.p99_upper_us), u(report.widget_publish.maximum_us),
        u(report.input_projection.count), u(report.projected_dabs), u(report.projected_samples),
        u(report.input_projection.total_us), u(report.input_projection.p50_upper_us),
        u(report.input_projection.p95_upper_us), u(report.input_projection.p99_upper_us), u(report.input_projection.maximum_us),
        u(report.input_tile_update.total_us), u(report.input_tile_update.p50_upper_us),
        u(report.input_tile_update.p95_upper_us), u(report.input_tile_update.p99_upper_us), u(report.input_tile_update.maximum_us),
        u(report.presentation_queue.count), u(report.presentation_queue.total_us), u(report.presentation_queue.p50_upper_us),
        u(report.presentation_queue.p95_upper_us), u(report.presentation_queue.p99_upper_us), u(report.presentation_queue.maximum_us),
        u(report.superseded_publications), report.pending_presentation ? 1 : 0);
    std::fflush(stderr);
}
template <class T> T take(ii::core::Result<T> result)
{
    if (!result)
    {
        if (result.error().cause)
            std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
    return std::move(*result);
}
void require(ii::core::Result<void> result)
{
    if (!result) {
        if (result.error().cause) std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
}
std::shared_ptr<const ii::gui::RasterImage> image(const RasterLayer& pixels)
{
    std::vector<std::uint8_t> rgba(pixels.pixels.size() * 4);
    for (std::size_t i = 0; i < pixels.pixels.size(); ++i)
    {
        const auto c = pixels.pixels[i];
        auto* p = rgba.data() + i * 4;
        p[0] = std::uint8_t(c >> 16);
        p[1] = std::uint8_t(c >> 8);
        p[2] = std::uint8_t(c);
        p[3] = std::uint8_t(c >> 24);
    }
    return take(ii::gui::rgba_image(pixels.width, pixels.height, std::move(rgba)));
}
#if CONGREGATION_LAYER_SLICE_API
// Process a detached sequence image in bounded tiles so a proof policy's
// per-tile limit is honored even when the complete sequence frame is larger.
std::expected<std::shared_ptr<const ii::gui::RasterImage>,std::string>
sequence_display_image(const RasterLayer& source,const std::optional<ProofPreviewSettings>& settings)
{
    try {
        if (!settings || (!settings->proof_colors && !settings->gamut_warning)) return image(source);
        if (!settings->maximum_pixels) return std::unexpected("Invalid proof tile budget");
        auto pixels=source;
        const auto tile_width=std::max<std::size_t>(1,std::min<std::size_t>(std::size_t(pixels.width),
            std::size_t(std::sqrt(double(settings->maximum_pixels)))));
        const auto tile_height=std::max<std::size_t>(1,settings->maximum_pixels/tile_width);
        std::vector<std::uint32_t> tile;
        for (std::size_t y=0;y<std::size_t(pixels.height);y+=tile_height)
            for (std::size_t x=0;x<std::size_t(pixels.width);x+=tile_width) {
                const auto width=std::min(tile_width,std::size_t(pixels.width)-x),
                    height=std::min(tile_height,std::size_t(pixels.height)-y);
                tile.resize(width*height);
                for (std::size_t row=0;row<height;++row)
                    std::copy_n(source.pixels.begin()+(y+row)*std::size_t(source.width)+x,width,tile.begin()+row*width);
                auto converted=ProofPreview{}.execute({std::uint32_t(width),std::uint32_t(height),tile,
                    settings->source_profile,settings->display_profile,settings->proof_profile,settings->proof_colors,
                    settings->gamut_warning,settings->warning_argb,settings->warning_opacity,settings->maximum_pixels,
                    settings->maximum_profile_bytes,settings->display_intent,settings->proof_intent,settings->black_point_compensation,
                    settings->mode,settings->vision_matrix,settings->legacy_mac_gamma,
                    settings->monitor_profile ? &*settings->monitor_profile : nullptr});
                if (!converted) return std::unexpected(converted.error());
                for (std::size_t row=0;row<height;++row)
                    std::copy_n(converted->begin()+row*width,width,pixels.pixels.begin()+(y+row)*std::size_t(pixels.width)+x);
            }
        return image(pixels);
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot prepare sequence display pixels: ")+error.what());
    }
}
#endif
bool hasNonlocalFilters(const Document& document)
{
    return std::ranges::any_of(document.layers, [](const auto& layer) {
        return std::ranges::any_of(layerProperties(layer).appearance.filters, [](const auto& filter) {
            return filter.enabled && filter.opacity > 0;
        });
    });
}
} // namespace
CanvasView::CanvasView(Artwork& artwork, std::size_t layer_budget)
    : artwork_(&artwork),
      paint_layer_budget_(std::clamp<std::size_t>(layer_budget, 1, canvas_tile_layer_budget)),
      stroke_profile_(stroke_profiling_enabled()),
      pointer_graphics_(std::make_unique<CanvasPointerDrawing>()) {}
CanvasView::~CanvasView()
{
    frame_lifetime_.reset();
    if (native_pointer_hidden_) (void)widget_.set_native_pointer_hidden(false);
    if (attached_) (void)widget_.set_frame_handler({}, false);
}
bool CanvasView::switch_document(Artwork& next)
{
    if (interaction_active() || polygon_active() || crop_active() || quick_mask_active() ||
        artwork_->stroke_active() || next.stroke_active())
        return false;
    if (artwork_ == &next) return true;

    // No old image, selection outline, clone source or pending stroke may be
    // interpreted in the coordinate space of a different document. Clear the
    // retained frame-handler work before changing the borrowed owner.
    clear_pointer();
    cache_.clear();
#if CONGREGATION_LAYER_SLICE_API
    sequence_pixels_.reset();sequence_image_.reset();pre_sequence_viewport_.reset();sequence_pixel_aspect_=1;
    sequence_navigation_only_=false;
#endif
    mirror_cache_.entries.clear();
    for (auto& images : presented_tiles_) images.clear();
    prepared_tiles_.clear();
    prepared_impact_.reset();
    prepared_render_ = false;
    pending_aspect_change_.reset();
    clone_mask_.reset(); clone_reference_.reset(); clone_source_.reset(); clone_aligned_offset_.reset();
#if CONGREGATION_LAYER_SLICE_API
    scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
#endif
    clone_source_layer_.clear(); clone_selected_.clear(); clone_document_.clear();
    clone_selection_.reset(); clone_tiled_selection_.reset(); clone_revision_ = 0;
    clone_preview_damage_.reset(); live_preview_damage_.reset();
    stroke_preview_available_.reset(); stroke_preview_region_.reset();
    stroke_render_pending_ = stroke_preview_unbounded_ = false;
    outline_key_.reset(); outline_image_.reset(); layer_edge_snapshot_.reset(); smart_guide_snapshot_.reset();
    hovered_note_id_.reset();hovered_note_revision_=0;
#if CONGREGATION_LAYER_SLICE_API
    slice_geometry_.reset();
    selected_guides_.clear();guide_gesture_.reset();
#endif
    frame_ = 0;
    artwork_ = &next;
    if (pattern_preview_) {
        pattern_preview_=false;
        if (pattern_preview_changed) pattern_preview_changed(false);
    }
    fit();
    return true;
}
void CanvasView::attach(ii::gui::Widget widget, ii::gui::Widget paint_host)
{
    cancel_brush_pointer();
    if (native_pointer_hidden_) (void)widget_.set_native_pointer_hidden(false);
    native_pointer_hidden_ = false;
    mouse_position_.reset();
    presented_pointer_.reset();
    pointer_overlay_ = {};
    if (attached_) (void)widget_.set_frame_handler({}, false);
    widget_ = widget;
    paint_host_ = paint_host;
    paint_overlay_ = {};
    paint_layers_.clear();
    presented_tiles_.clear();
    const auto lifetime = std::weak_ptr<int>(frame_lifetime_);
    frame_handler_ready_ = bool(widget_.set_frame_handler(
        [this, lifetime](ii::runtime::Clock::time_point) -> ii::core::Result<bool> {
            if (lifetime.expired()) return false;
            if (stroke_render_pending_)
                render_stroke(stroke_preview_unbounded_ ? std::nullopt : stroke_preview_region_);
            return false;
        }, false));
    auto bounds = take(widget.snapshot()).bounds;
    viewport_.width = bounds.width;
    viewport_.height = bounds.height;
    if (!paint_host_.is_null()) {
        require(paint_host_.set_content_input_passthrough(true));
        resize_paint_layers();
    }
    attached_ = true;
    fit();
}
double CanvasView::horizontal_scale() const noexcept
{
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_pixels_) return viewport_.scale*(pixel_aspect_correction_ ? sequence_pixel_aspect_ : 1.);
#endif
    const auto& ratio = artwork_->document().pixelAspectRatio;
    return viewport_.scale * (pixel_aspect_correction_ && ratio.numerator && ratio.denominator
        ? double(ratio.numerator) / ratio.denominator : 1.0);
}
bool CanvasView::prepare_layer_snap(std::span<const std::string> excluded)
{
    snap_layer_snapshot_.reset();
    if (!snap_settings.enabled || (!snap_settings.layers && !snap_settings.slices && !snap_settings.guides)) return true;
    if (frame_ < 0) { report_error("Invalid layer snap frame"); return false; }
    const auto revision = artwork_->revision();
    constexpr std::uint64_t pixel_budget = 64ULL * 1024 * 1024;
    constexpr std::size_t layer_budget = 4096;
    try {
        SnapLayerTargets targets;
        if (snap_settings.layers) {
            auto layers=collect_snap_layer_targets({artwork_->document(),static_cast<FrameIndex>(frame_),
                                                    excluded,pixel_budget,layer_budget,measure_artboard_snap_content});
            if (!layers) { report_error(layers.error()); return false; }
            targets=std::move(*layers);
        }
        if (snap_settings.slices) {
#if CONGREGATION_LAYER_SLICE_API
            auto slice_targets=collect_snap_slice_targets({artwork_->document(),excluded,
                layer_slice_work_budget(artwork_->history_budget())});
            if (!slice_targets) { report_error(slice_targets.error()); return false; }
            targets.x.insert(targets.x.end(),slice_targets->x.begin(),slice_targets->x.end());
            targets.y.insert(targets.y.end(),slice_targets->y.begin(),slice_targets->y.end());
#else
            report_error("Slice snap targets are unavailable"); return false;
#endif
        }
        if (snap_settings.guides) {
#if CONGREGATION_LAYER_SLICE_API
            const auto* selected=findLayer(artwork_->document(),artwork_->selected());
            const auto scope=selected ? layerProperties(*selected).artboardId.value_or(std::string{}) : std::string{};
            auto guide_targets=guide_snap_targets(artwork_->document(),scope,SerializationLimits{}.maximumGuides);
            if (!guide_targets) {report_error(guide_targets.error());return false;}
            targets.x.insert(targets.x.end(),guide_targets->x.begin(),guide_targets->x.end());
            targets.y.insert(targets.y.end(),guide_targets->y.begin(),guide_targets->y.end());
#else
            report_error("Guide snap targets are unavailable");return false;
#endif
        }
        if (snap_settings.document_bounds && artwork_->document().canvasMode == CanvasMode::Finite) {
            const auto region = artwork_->active_canvas_region();
            targets.x.insert(targets.x.begin(), {double(region.origin.x), double(region.origin.x) + region.extent.width});
            targets.y.insert(targets.y.begin(), {double(region.origin.y), double(region.origin.y) + region.extent.height});
        }
        if (artwork_->revision() != revision) {
            report_error("The document changed while preparing layer snap targets");
            return false;
        }
        snap_layer_snapshot_ = LayerSnapSnapshot{std::move(targets), revision, frame_,
            std::vector<std::string>{excluded.begin(), excluded.end()}, true};
        return true;
    } catch (const std::bad_alloc&) {
        report_error("Insufficient memory to prepare layer snap targets");
        return false;
    }
}

void CanvasView::prepare_smart_guides(std::span<const std::string> moving) noexcept
{
    smart_guide_snapshot_.reset();
    if (!smart_guides_visible || !extras || frame_<0 || artwork_->recovery().empty() || pattern_preview_) return;
    constexpr std::uint64_t pixel_budget=64ULL*1024*1024;
    constexpr std::size_t layer_budget=4096;
    try {
        const auto& document=artwork_->document();
        auto targets=collect_snap_layer_targets({document,static_cast<FrameIndex>(frame_),moving,
                                                  pixel_budget,layer_budget,measure_artboard_snap_content});
        if (!targets || targets->x.size()!=targets->y.size() || targets->x.size()%2) return;
        const auto add_centers=[](const std::vector<double>& pairs) {
            std::vector<double> values;values.reserve(pairs.size()/2*3+3);
            for (std::size_t i=0;i<pairs.size();i+=2) {
                const double center=pairs[i]/2+pairs[i+1]/2;
                if (!std::isfinite(center)) return std::vector<double>{};
                values.insert(values.end(),{pairs[i],center,pairs[i+1]});
            }
            return values;
        };
        SmartGuideSnapshot next;
        next.targets.x=add_centers(targets->x);next.targets.y=add_centers(targets->y);
        if ((!targets->x.empty() && next.targets.x.empty()) || (!targets->y.empty() && next.targets.y.empty())) return;
        if (document.canvasMode==CanvasMode::Finite) {
            const auto region=artwork_->active_canvas_region();
            if (region.extent.width>0 && region.extent.height>0) {
                const double x=region.origin.x,y=region.origin.y,w=region.extent.width,h=region.extent.height;
                next.targets.x.insert(next.targets.x.end(),{x,x+w/2,x+w});
                next.targets.y.insert(next.targets.y.end(),{y,y+h/2,y+h});
            }
        }
        if (!moving.empty()) {
            LayerContentBounds combined;auto remaining=pixel_budget;
            for (const auto& id:moving) {
                const auto* layer=findLayer(document,id);if (!layer) return;
                const auto& properties=layerProperties(*layer);const auto& appearance=properties.appearance;
                if ((appearance.rasterMask && appearance.rasterMask->enabled) ||
                    (appearance.vectorMask && appearance.vectorMask->enabled) ||
                    (appearance.maskStackEnabled && !appearance.maskStack.empty()) ||
                    appearance.clippedToBelow || appearance.blendIf) return;
                const auto bounds=properties.artboardId ?
                    measure_artboard_snap_content(document,*layer,static_cast<FrameIndex>(frame_),remaining) :
                    measure_layer_content(document,*layer,static_cast<FrameIndex>(frame_),remaining);
                if (!bounds) return;
                if (!bounds->any) continue;
                if (!combined.any) combined=*bounds;
                else {
                    combined.left=std::min(combined.left,bounds->left);combined.right=std::max(combined.right,bounds->right);
                    combined.top=std::min(combined.top,bounds->top);combined.bottom=std::max(combined.bottom,bounds->bottom);
                }
            }
            if (!combined.any) return;
            next.moving=combined;
        }
        next.revision=artwork_->revision();next.frame=frame_;smart_guide_snapshot_=std::move(next);
    } catch (...) {
        // A nonessential visual aid may never prevent the user's edit.
        smart_guide_snapshot_.reset();
    }
}
std::expected<Point, std::string_view> CanvasView::snapped_point(Point point) const noexcept
{
    if (!snap_settings.enabled) return point;
    const std::array anchors_x{point.x}, anchors_y{point.y};
    const auto result = snapped_translation(anchors_x, anchors_y);
    if (!result) return std::unexpected(result.error());
    const Point output{point.x + result->x, point.y + result->y};
    if (!std::isfinite(output.x) || !std::isfinite(output.y))
        return std::unexpected("Snapped coordinates exceed numeric range");
    return output;
}
std::expected<Point, std::string_view> CanvasView::snapped_translation(
    std::span<const double> anchors_x, std::span<const double> anchors_y) const noexcept
{
    if (!snap_settings.enabled) return Point{};
    const double scale_x = horizontal_scale(), scale_y = viewport_.scale;
    if (!std::isfinite(scale_x) || !std::isfinite(scale_y) || scale_x <= 0 || scale_y <= 0)
        return std::unexpected("Invalid canvas scale for snapping");
    std::array<double, 2> document_x{}, document_y{};
    std::size_t count = 0;
    if (!snap_settings.layers && !snap_settings.slices && !snap_settings.guides && snap_settings.document_bounds && artwork_->document().canvasMode == CanvasMode::Finite) {
        const auto region = artwork_->active_canvas_region();
        document_x = {double(region.origin.x), double(region.origin.x) + region.extent.width};
        document_y = {double(region.origin.y), double(region.origin.y) + region.extent.height};
        count = 2;
    }
    std::span<const double> target_x = std::span<const double>{document_x}.first(count);
    std::span<const double> target_y = std::span<const double>{document_y}.first(count);
    if (snap_settings.layers || snap_settings.slices || snap_settings.guides) {
        if (!snap_layer_snapshot_ || !snap_layer_snapshot_->targets_ready || snap_layer_snapshot_->revision != artwork_->revision() ||
            snap_layer_snapshot_->frame != frame_)
            return std::unexpected("The document or frame changed during layer snapping");
        target_x = snap_layer_snapshot_->targets.x;
        target_y = snap_layer_snapshot_->targets.y;
    }
    std::optional<SnapGrid> grid_x, grid_y;
    if (snap_settings.grid && grid && extras) {
        // The drawing path uses the same minimum screen spacing, so the
        // targets remain on visible lines even at very small zoom levels.
        grid_x = SnapGrid{0, std::max<double>(Metric::gridMinimumStep, Metric::gridDocumentStep * scale_x) / scale_x};
        grid_y = SnapGrid{0, std::max<double>(Metric::gridMinimumStep, Metric::gridDocumentStep * scale_y) / scale_y};
    }
    const auto candidates_x = target_x.size() + std::size_t(grid_x.has_value());
    const auto candidates_y = target_y.size() + std::size_t(grid_y.has_value());
    if ((candidates_x && anchors_x.size() > std::numeric_limits<std::size_t>::max() / candidates_x) ||
        (candidates_y && anchors_y.size() > std::numeric_limits<std::size_t>::max() / candidates_y))
        return std::unexpected("Snap comparison count exceeds numeric range");
    const auto horizontal = anchors_x.size() * candidates_x;
    const auto vertical = anchors_y.size() * candidates_y;
    // The solver validates input lengths as well as comparisons. Even an
    // empty target set must leave enough authority to inspect all anchors.
    const auto validation = std::max({std::size_t{2}, anchors_x.size(), anchors_y.size(),
                                      target_x.size(), target_y.size()});
    if (vertical > std::numeric_limits<std::size_t>::max() - validation ||
        horizontal > std::numeric_limits<std::size_t>::max() - validation - vertical)
        return std::unexpected("Snap comparison count exceeds numeric range");
    // Photoshop describes an approximately eight-screen-pixel attraction
    // radius; the target snapshot and comparison count are both bounded.
    constexpr double tolerance_pixels = 8;
    const SnapRequest request{true, false, tolerance_pixels, horizontal + vertical + validation,
        {anchors_x, target_x, grid_x, scale_x},
        {anchors_y, target_y, grid_y, scale_y}};
    const auto result = resolve_snap(request);
    if (!result) return std::unexpected(result.error());
    return Point{result->x, result->y};
}
std::expected<Point, std::string> CanvasView::snapped_layer_point(
    Point point, std::span<const std::string> selected, bool bypass) const
{
    const auto& document = artwork_->document();
    if (snap_layer_snapshot_ && (snap_layer_snapshot_->revision != artwork_->revision() ||
                                 snap_layer_snapshot_->frame != frame_ ||
                                 !std::ranges::equal(snap_layer_snapshot_->excluded, selected)))
        return std::unexpected("The document, frame or moving layers changed during layer snapping");
    if (!snap_settings.enabled || bypass ||
        (!(snap_settings.grid && grid && extras) &&
         !(snap_settings.document_bounds && document.canvasMode == CanvasMode::Finite) &&
         !snap_settings.layers && !snap_settings.slices && !snap_settings.guides)) return point;
    try {
        LayerContentBounds bounds;
        // The same shared 64 Mi-pixel measurement budget is used by layer
        // alignment. No partially measured result is applied to a document.
        std::uint64_t remaining = 64ULL * 1024 * 1024;
        for (const auto& id : selected) {
            const auto* layer = findLayer(document, id);
            if (!layer) return std::unexpected("A moving layer no longer exists");
            const auto& appearance = layerProperties(*layer).appearance;
            if ((appearance.rasterMask && appearance.rasterMask->enabled) ||
                (appearance.vectorMask && appearance.vectorMask->enabled) ||
                (appearance.maskStackEnabled && !appearance.maskStack.empty()) ||
                appearance.clippedToBelow || appearance.blendIf)
                return std::unexpected("Cannot measure masked or clipped content for snapping");
            const auto measured = measure_layer_content(document, *layer, static_cast<FrameIndex>(frame_), remaining);
            if (!measured) return std::unexpected(measured.error());
            if (!measured->any) continue;
            if (!bounds.any) bounds = *measured;
            else {
                bounds.left = std::min(bounds.left, measured->left);
                bounds.top = std::min(bounds.top, measured->top);
                bounds.right = std::max(bounds.right, measured->right);
                bounds.bottom = std::max(bounds.bottom, measured->bottom);
            }
        }
        if (!bounds.any) return std::unexpected("The moving layer has no measurable content");
        const double dx = point.x - down_.x, dy = point.y - down_.y;
        // Edges precede centers in a distance tie, avoiding a jump across the
        // document boundary when both are equally close to one target.
        const std::array x{bounds.left + dx, bounds.right + dx, (bounds.left + bounds.right) / 2 + dx};
        const std::array y{bounds.top + dy, bounds.bottom + dy, (bounds.top + bounds.bottom) / 2 + dy};
        const auto correction = snapped_translation(x, y);
        if (!correction) return std::unexpected(std::string(correction.error()));
        const Point output{point.x + correction->x, point.y + correction->y};
        if (!std::isfinite(output.x) || !std::isfinite(output.y))
            return std::unexpected("Snapped layer coordinates exceed numeric range");
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to measure snapping targets");
    }
}
Point CanvasView::unreflected_world(double x, double y) const
{
    return {(x - viewport_.x) / horizontal_scale(), (y - viewport_.y) / viewport_.scale};
}
Point CanvasView::world(double x, double y) const
{
    return unreflected_world(view_flipped_ ? viewport_.width - x : x, y);
}
ii::gui::WidgetInput CanvasView::localize_input(const ii::gui::WidgetInput& event) const
{
    auto local = event;
    if (event.local_position) {
        local.x = event.local_position->x;
        local.y = event.local_position->y;
    } else if (attached_) {
        // Directly injected inputs may use window coordinates and do not have
        // the widget-local position populated by iiGUI's input dispatcher.
        const auto bounds = take(widget_.snapshot()).bounds;
        local.x -= bounds.x;
        local.y -= bounds.y;
    }
    return local;
}
void CanvasView::resize(ii::gui::Rect r)
{
    const auto old_width=viewport_.width,old_height=viewport_.height;
    viewport_.width = r.width;
    viewport_.height = r.height;
    if (attached_) {
        resize_paint_layers();
        if(fitted_)fit();
        else { viewport_.x+=(r.width-old_width)/2;viewport_.y+=(r.height-old_height)/2;render(); }
    }
}

void CanvasView::resize_paint_layers()
{
    if (paint_host_.is_null()) return;
    const ii::gui::Rect frame{0, 0, float(viewport_.width), float(viewport_.height)};
    require(paint_host_.set_frame(frame));
    for (const auto& layer : paint_layers_) require(layer.set_frame(frame));
    if (!paint_overlay_.is_null()) require(paint_overlay_.set_frame(frame));
    if (!pointer_overlay_.is_null()) require(pointer_overlay_.set_frame(frame));
}

void CanvasView::present_pointer(std::optional<ii::gui::ImageRun> image, bool hide_system)
{
    if (presented_pointer_ != image) {
        ii::gui::WidgetDrawing drawing;
        if (image) drawing.images.push_back(*image);
        if (pointer_overlay_.set_drawing(std::move(drawing))) presented_pointer_ = std::move(image);
        else hide_system = false;
    }
    const bool hidden = hide_system && presented_pointer_.has_value();
    if (hidden != native_pointer_hidden_ && widget_.set_native_pointer_hidden(hidden))
        native_pointer_hidden_ = hidden;
}

void CanvasView::refresh_pointer()
{
    if (pointer_overlay_.is_null()) return;
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_navigation_only_) return present_pointer({});
#endif
    const ii::gui::Size size{viewport_.width, viewport_.height};
    if (presentation || space_ || panning_ || zooming_) return present_pointer({});

    using Mode = BrushPointerGesture::Mode;
    if (brush_pointer_ && brush_pointer_->mode == Mode::sample_color) {
        const auto& gesture = *brush_pointer_;
        if (!gesture.comparison) return present_pointer({});
        const auto [sampled, previous] = *gesture.comparison;
        return present_pointer(pointer_graphics_->eyedropper({sampled, previous}, gesture.origin, size),
                               gesture.device == ii::gui::PointerDevice::mouse);
    }
    if (!mouse_position_ || (tool != "brush" && tool != "eraser" && tool != "clone-stamp"))
        return present_pointer({});

    const auto shape = settings.engineState ? settings.engineState->rasterizer.shape : BrushShape{};
    const auto angle = view_flipped_ ? std::numbers::pi - shape.angleRadians : shape.angleRadians;
    present_pointer(pointer_graphics_->brush({brush_size * viewport_.scale, shape.roundness,
                                              angle, shape.kind, horizontal_scale() / viewport_.scale},
                                             *mouse_position_, size), true);
}

void CanvasView::clear_pointer()
{
    mouse_position_.reset();
    if (brush_pointer_) brush_pointer_->comparison.reset();
    if (!pointer_overlay_.is_null()) present_pointer({});
}

void CanvasView::present_drawing(ii::gui::WidgetDrawing drawing, std::size_t tile_count)
{
    if (view_flipped_) {
        auto reflected = mirror_canvas_drawing(drawing, viewport_.width, mirror_cache_);
        if (!reflected) throw std::runtime_error(reflected.error());
        drawing = std::move(*reflected);
    }
    const auto present = [](ii::gui::Widget widget, ii::gui::WidgetDrawing value) {
        auto result = widget.set_drawing(std::move(value));
        if (!result && result.error().code != ii::core::ErrorCode::closed) require(std::move(result));
    };
    if (paint_host_.is_null()) {
        present(widget_, std::move(drawing));
        return;
    }
    const auto group_size = canvas_tile_group_size(tile_count, paint_layer_budget_);
    const auto needed_layers = tile_count / group_size + (tile_count % group_size != 0);
    if (paint_overlay_.is_null() || needed_layers > paint_layers_.size()) {
        std::vector<ii::gui::Widget> layers;
        ii::gui::Widget overlay, pointer;
        const auto count = std::max(needed_layers, paint_layers_.size());
        const ii::gui::Size size{viewport_.width, viewport_.height};
        const ii::gui::Rect frame{0, 0, float(viewport_.width), float(viewport_.height)};
        require(paint_host_.set_content([&](ii::gui::WidgetBuilder& builder) -> ii::core::Result<void> {
            auto root = builder.absolute_stack({}, "canvas-layer-root", size);
            if (!root) return std::unexpected(root.error());
            layers.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                auto layer = builder.absolute_stack(*root, "canvas-tile-" + std::to_string(i), size);
                if (!layer) return std::unexpected(layer.error());
                if (auto placed = layer->set_frame(frame); !placed) return placed;
                layers.push_back(*layer);
            }
            auto top = builder.absolute_stack(*root, "canvas-overlay", size);
            if (!top) return std::unexpected(top.error());
            if (auto placed = top->set_frame(frame); !placed) return placed;
            overlay = *top;
            auto cursor = builder.absolute_stack(*root, "canvas-pointer", size);
            if (!cursor) return std::unexpected(cursor.error());
            if (auto placed = cursor->set_frame(frame); !placed) return placed;
            pointer = *cursor;
            return {};
        }));
        paint_layers_ = std::move(layers);
        paint_overlay_ = overlay;
        pointer_overlay_ = pointer;
        presented_pointer_.reset();
        refresh_pointer();
        presented_tiles_.assign(paint_layers_.size(), {});
    }
    ii::gui::WidgetDrawing overlay;
    overlay.images_before_text = true;
    overlay.images.assign(std::make_move_iterator(drawing.images.begin() + tile_count),
                          std::make_move_iterator(drawing.images.end()));
    overlay.texts = std::move(drawing.texts);
    for (std::size_t i = 0; i < paint_layers_.size(); ++i) {
        std::vector<ii::gui::ImageRun> images;
        if (i < needed_layers) {
            const auto first = i * group_size;
            const auto last = first + std::min(group_size, tile_count - first);
            images.assign(drawing.images.begin() + first, drawing.images.begin() + last);
        }
        if (presented_tiles_[i] == images) continue;
        ii::gui::WidgetDrawing tile;
        tile.images_before_text = true;
        tile.images = images;
        present(paint_layers_[i], std::move(tile));
        presented_tiles_[i] = std::move(images);
    }
    drawing.images.clear();
    present(widget_, std::move(drawing));
    present(paint_overlay_, std::move(overlay));
}
void CanvasView::fit()
{
    fitted_=true;
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_pixels_) {
        const double factor=horizontal_scale()/viewport_.scale;
        const auto fitted=editor::fit(viewport_.width,viewport_.height,sequence_pixels_->width*factor,sequence_pixels_->height);
        viewport_.scale=fitted.scale;viewport_.x=fitted.x;viewport_.y=fitted.y;render();return;
    }
#endif
    const auto& extent = artwork_->document().extent;
    const double factor = horizontal_scale() / viewport_.scale;
    const auto fitted=editor::fit(viewport_.width,viewport_.height,extent.width * factor,extent.height);
    viewport_.scale=fitted.scale;
    const auto origin = canvasOrigin(artwork_->document());
    viewport_.x = fitted.x - origin.x * horizontal_scale();
    viewport_.y = fitted.y - origin.y * viewport_.scale;
    render();
}
bool CanvasView::fit_artboard()
{
    const auto& document = artwork_->document();
    const auto* selected = findLayer(document, artwork_->selected());
    if (!selected) return false;
    const auto& owner = layerProperties(*selected).artboardId;
    const auto* board = owner ? findArtboard(document, *owner) : nullptr;
    if (!board || board->region.extent.width <= 0 || board->region.extent.height <= 0 ||
        !std::isfinite(viewport_.width) || !std::isfinite(viewport_.height) ||
        viewport_.width <= 0 || viewport_.height <= 0)
        return false;
    const auto& region = board->region;
    const double factor = horizontal_scale() / viewport_.scale;
    const auto target = editor::fit(viewport_.width, viewport_.height,
                                    region.extent.width * factor, region.extent.height);
    if (!std::isfinite(target.scale) || target.scale <= 0) return false;
    fitted_ = false;
    viewport_.scale = target.scale;
    viewport_.x = target.x - region.origin.x * horizontal_scale();
    viewport_.y = target.y - region.origin.y * target.scale;
    render();
    return true;
}
void CanvasView::zoom(double factor, double x, double y)
{
    if (!std::isfinite(factor) || factor <= 0)
        return;
    if (x < 0)
        x = viewport_.width / 2;
    if (y < 0)
        y = viewport_.height / 2;
    fitted_=false;
    const auto point = world(x, y);
    viewport_.scale = std::clamp(viewport_.scale * factor, 1. / 64, editor::maximum_canvas_zoom);
    viewport_.x = (view_flipped_ ? viewport_.width - x : x) - point.x * horizontal_scale();
    viewport_.y = y - point.y * viewport_.scale;
    render();
}
bool CanvasView::set_view_flipped(bool flipped)
{
    if (view_flipped_ == flipped) return true;
    if (interaction_active() || polygon_active() || crop_active() || artwork_->stroke_active() ||
        (quick_mask_ && quick_mask_->stroke_active())) return false;
    const bool previous = view_flipped_;
    view_flipped_ = flipped;
    try {
        render();
        refresh_pointer();
        return true;
    } catch (...) {
        view_flipped_ = previous;
        // A presentation may have succeeded before pointer refresh failed.
        // Restore the prior drawing when possible, preserving the first error.
        try { render(); refresh_pointer(); } catch (...) {}
        throw;
    }
}
bool CanvasView::set_pixel_aspect_correction(bool enabled)
{
    if (pixel_aspect_correction_ == enabled) return true;
    if (interaction_active() || polygon_active() || crop_active() || artwork_->stroke_active() ||
        (quick_mask_ && quick_mask_->stroke_active())) return false;
    const auto previous_x = viewport_.x;
    const auto previous_fitted = fitted_;
    const auto center = world(viewport_.width / 2, viewport_.height / 2);
    pixel_aspect_correction_ = enabled;
    viewport_.x = viewport_.width / 2 - center.x * horizontal_scale();
    fitted_ = false;
    try {
        render(); refresh_pointer(); return true;
    } catch (...) {
        pixel_aspect_correction_ = !enabled; viewport_.x = previous_x; fitted_ = previous_fitted;
        try { render(); refresh_pointer(); } catch (...) {}
        throw;
    }
}
bool CanvasView::set_pattern_preview(bool enabled)
{
    if (pattern_preview_==enabled) return true;
    if (interaction_active() || polygon_active() || crop_active() || quick_mask_active() || artwork_->stroke_active())
        return false;
    const auto& document=artwork_->document();
    if (enabled && (document.canvasMode!=CanvasMode::Finite || !document.artboards.empty() ||
        document.extent.width<=0 || document.extent.height<=0)) return false;
#if CONGREGATION_LAYER_SLICE_API
    if (enabled && sequence_navigation_only_) return false;
#endif
    pattern_preview_=enabled;
    try {render();refresh_pointer();return true;}
    catch (...) {pattern_preview_=!enabled;try {render();refresh_pointer();} catch (...) {} throw;}
}
std::expected<void,std::string> CanvasView::set_proof_preview(std::optional<ProofPreviewSettings> next)
{
    if (interaction_active() || polygon_active() || crop_active() || artwork_->stroke_active() ||
        (quick_mask_ && quick_mask_->stroke_active()))
        return std::unexpected("Finish the current canvas interaction before changing the proof");
    if (next && (next->proof_colors || next->gamut_warning)) {
        // Validate even an unattached view before its owner publishes state.
        const std::array<std::uint32_t,1> sample{0xffff0000U};
        auto checked=ProofPreview{}.execute({1,1,sample,next->source_profile,next->display_profile,next->proof_profile,
            next->proof_colors,next->gamut_warning,next->warning_argb,next->warning_opacity,
            next->maximum_pixels,next->maximum_profile_bytes,next->display_intent,next->proof_intent,
            next->black_point_compensation,next->mode,next->vision_matrix,next->legacy_mac_gamma,
            next->monitor_profile ? &*next->monitor_profile : nullptr});
        if (!checked) return std::unexpected(checked.error());
    }
    auto previous=std::move(proof_preview_);
    auto previous_cache=std::move(cache_);
#if CONGREGATION_LAYER_SLICE_API
    auto previous_sequence_image=std::move(sequence_image_);
#endif
    proof_preview_=std::move(next);
    try {
        render();
        return {};
    } catch (const std::exception& error) {
        proof_preview_=std::move(previous);
        cache_=std::move(previous_cache);
#if CONGREGATION_LAYER_SLICE_API
        sequence_image_=std::move(previous_sequence_image);
#endif
        try { render(); } catch (...) {}
        return std::unexpected(std::string(error.what()));
    } catch (...) {
        proof_preview_=std::move(previous);
        cache_=std::move(previous_cache);
#if CONGREGATION_LAYER_SLICE_API
        sequence_image_=std::move(previous_sequence_image);
#endif
        try { render(); } catch (...) {}
        return std::unexpected("Cannot present the screen proof");
    }
}
#if CONGREGATION_LAYER_SLICE_API
bool CanvasView::set_sequence_navigation_only(bool enabled) noexcept
{
    if (enabled && (interaction_active() || polygon_active() || crop_active() || quick_mask_active() || artwork_->stroke_active()))
        return false;
    sequence_navigation_only_=enabled;
    return true;
}
std::expected<void,std::string> CanvasView::set_sequence_preview(std::shared_ptr<const RasterLayer> pixels,double aspect)
{
    // Replacing an equally sized sequence frame does not change the coordinate
    // system and is safe during a pan or zoom gesture on the owner thread.
    const bool same_extent=sequence_pixels_ && pixels && pixels->width==sequence_pixels_->width &&
        pixels->height==sequence_pixels_->height && aspect==sequence_pixel_aspect_;
    const bool navigating=same_extent && (panning_ || zooming_) && !brush_pointer_;
    if ((interaction_active() && !navigating) || polygon_active() || crop_active() || quick_mask_active() || artwork_->stroke_active())
        return std::unexpected("Finish the current canvas interaction before changing the sequence preview");
    if (pixels && (pixels->width<=0 || pixels->height<=0 || !std::isfinite(aspect) || aspect<=0 ||
        std::uint64_t(pixels->width)*std::uint64_t(pixels->height)!=pixels->pixels.size()))
        return std::unexpected("The sequence preview pixels or aspect ratio are invalid");
    auto old_pixels=sequence_pixels_;auto old_image=sequence_image_;
    const auto old_aspect=sequence_pixel_aspect_;
    const auto old_viewport=viewport_;
    const auto old_saved=pre_sequence_viewport_;const auto old_fitted=fitted_,old_saved_fitted=pre_sequence_fitted_;
    const bool entering=!sequence_pixels_ && bool(pixels),exiting=bool(sequence_pixels_) && !pixels;
    const bool extent_changed=pixels && (!sequence_pixels_ || pixels->width!=sequence_pixels_->width ||
                                         pixels->height!=sequence_pixels_->height || aspect!=sequence_pixel_aspect_);
    if (entering) {pre_sequence_viewport_=viewport_;pre_sequence_fitted_=fitted_;}
    sequence_pixels_=std::move(pixels);sequence_image_.reset();sequence_pixel_aspect_=sequence_pixels_ ? aspect : 1.;
    try {
        if (exiting && pre_sequence_viewport_) {
            viewport_=*pre_sequence_viewport_;fitted_=pre_sequence_fitted_;pre_sequence_viewport_.reset();render();
        } else if (extent_changed) fit();
        else render();
        return {};
    } catch (const std::exception& error) {
        sequence_pixels_=std::move(old_pixels);sequence_image_=std::move(old_image);sequence_pixel_aspect_=old_aspect;
        viewport_=old_viewport;pre_sequence_viewport_=old_saved;fitted_=old_fitted;pre_sequence_fitted_=old_saved_fitted;
        try {render();} catch (...) {}
        return std::unexpected(std::string(error.what()));
    } catch (...) {
        sequence_pixels_=std::move(old_pixels);sequence_image_=std::move(old_image);sequence_pixel_aspect_=old_aspect;
        viewport_=old_viewport;pre_sequence_viewport_=old_saved;fitted_=old_fitted;pre_sequence_fitted_=old_saved_fitted;
        try {render();} catch (...) {}
        return std::unexpected("Cannot present the sequence preview");
    }
}
#endif
void CanvasView::set_zoom(double scale)
{
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(viewport_.scale) || viewport_.scale <= 0)
        return;
    zoom(scale / viewport_.scale);
}
void CanvasView::initialize_document()
{
    cancel_brush_pointer();
    cache_.clear();
    prepared_tiles_.clear();
    prepared_impact_.reset();
    pending_aspect_change_.reset();
    clone_preview_damage_.reset();
    live_preview_damage_.reset();
    render();
}
void CanvasView::prepare_change(const DocumentChange& change, const Document& before, const Document& after)
{
    prepared_impact_ = change.impact;
    prepared_tiles_.clear();
    prepared_render_ = change.geometry;
    if (before.artboards != after.artboards) prepared_render_ = true;
    pending_aspect_change_.reset();
#if CONGREGATION_LAYER_SLICE_API
    // Notes are a view overlay, so a header-only edit has no damaged raster
    // tiles. Republish the overlay on import, Undo and Redo nonetheless.
    if (before.notes != after.notes || before.countGroups != after.countGroups) prepared_render_ = true;
#endif
    if (pixel_aspect_correction_ && before.pixelAspectRatio != after.pixelAspectRatio &&
        before.pixelAspectRatio.denominator && after.pixelAspectRatio.denominator) {
        pending_aspect_change_ = std::pair{
            double(before.pixelAspectRatio.numerator) / before.pixelAspectRatio.denominator,
            double(after.pixelAspectRatio.numerator) / after.pixelAspectRatio.denominator};
        prepared_render_ = true;
    }
    if (!change.impact || change.kind == DocumentChangeKind::name) return;

    // Group membership, visibility and isolation affect compositing without
    // changing an individual layer record. The serialized edit impact cannot
    // name those descendants, so conservatively discard cached tiles whenever
    // the group tree changes, including received edits and undo/redo.
    if (before.relations.groups != after.relations.groups) {
        prepared_render_ = true;
        for (const auto& [key, image] : cache_) { (void)image; prepared_tiles_.push_back(key); }
        return;
    }

    const auto& impact = *change.impact;
    const auto includes = [](const auto& ids, const std::string& id) {
        return std::ranges::find(ids, id) != ids.end();
    };
    const auto as_damage = [](CanvasRegion region) {
        return StrokeDamage{double(region.origin.x), double(region.origin.y),
            double(region.origin.x) + region.extent.width, double(region.origin.y) + region.extent.height};
    };
    const auto project = [](CanvasRegion region, const auto& t) {
        const double l = double(region.origin.x) - 1, r = double(region.origin.x) + region.extent.width + 1;
        const double u = double(region.origin.y) - 1, b = double(region.origin.y) + region.extent.height + 1;
        const auto map = [&](double x, double y) {
            return Point{t.m11*x + t.m21*y + t.translationX, t.m12*x + t.m22*y + t.translationY};
        };
        const std::array corners{map(l,u), map(l,b), map(r,u), map(r,b)};
        StrokeDamage damage{corners.front().x, corners.front().y, corners.front().x, corners.front().y};
        for (const auto& corner : corners) {
            damage.left = std::min(damage.left, corner.x); damage.top = std::min(damage.top, corner.y);
            damage.right = std::max(damage.right, corner.x); damage.bottom = std::max(damage.bottom, corner.y);
        }
        return damage;
    };
    const auto affine_equal = [](const auto& a, const auto& b) {
        return std::tie(a.m11,a.m12,a.m21,a.m22,a.translationX,a.translationY) ==
               std::tie(b.m11,b.m12,b.m21,b.m22,b.translationX,b.translationY);
    };
    const auto damage_at = [&](FrameIndex frame) {
        std::vector<StrokeDamage> result;
        if (canvasRegion(before) != canvasRegion(after)) {
            result.push_back(as_damage(canvasRegion(before)));
            result.push_back(as_damage(canvasRegion(after)));
        }
        for (const auto* doc : {&before, &after}) {
            const auto& other = doc == &before ? after : before;
            for (const auto& board : doc->artboards)
                if (board.visible && includes(impact.artboards, board.id))
                    result.push_back(as_damage(board.region));
            std::set<std::size_t> maskUsers;
            const auto masks = [&](const std::string& asset) {
                for (const auto& reference : assetReferences(*doc, asset))
                    if (reference.kind != AssetReferenceKind::Content) maskUsers.insert(reference.layerIndex);
            };
            for (const auto& id : impact.assets) masks(id);
            for (const auto& pixels : impact.pixels) masks(pixels.asset);
            for (std::size_t i = 0; i < doc->layers.size(); ++i) {
                const auto& layer = doc->layers[i];
                const auto& p = layerProperties(layer);
                const auto sample = sampleLayerAt(*doc, layer, frame);
                const auto* asset = sample.visible && sample.opacity > 0 ? resolveAssetAt(*doc, layer, frame) : nullptr;
                if (!asset) continue;
                const auto& id = assetId(*asset);
                const auto pixels = std::ranges::find(impact.pixels, id, &IiscRasterChange::asset);
                bool whole = includes(impact.assets, id) || maskUsers.contains(i) ||
                    (change.timing && std::holds_alternative<VideoLayer>(layer));
                if (!whole && includes(impact.layers, p.id)) {
                    const auto* previous = findLayer(other, p.id);
                    if (!previous) whole = true;
                    else {
                        const auto prior = sampleLayerAt(other, *previous, frame);
                        const auto* content = resolveAssetAt(other, *previous, frame);
                        const auto& old = layerProperties(*previous);
                        const auto oldIndex = std::size_t(previous - other.layers.data());
                        whole = !prior.visible || sample.opacity != prior.opacity || !affine_equal(sample.transform, prior.transform) ||
                            p.blendMode != old.blendMode || p.appearance != old.appearance || p.artboardId != old.artboardId ||
                            !content || assetId(*content) != id || i != oldIndex;
                        if (const auto* video = std::get_if<VideoLayer>(&layer)) {
                            whole |= videoFrameIndexAt(*doc,*video,frame) !=
                                (std::holds_alternative<VideoLayer>(*previous)
                                     ? videoFrameIndexAt(other,std::get<VideoLayer>(*previous),frame) : std::nullopt);
#if CONGREGATION_LAYER_SLICE_API
                            const auto* edited=videoFrameOverrideAt(*doc,*video,frame);
                            const auto* oldVideo=std::get_if<VideoLayer>(previous);
                            const auto* oldEdited=oldVideo ? videoFrameOverrideAt(other,*oldVideo,frame) : nullptr;
                            whole |= (edited ? edited->id : std::string{}) != (oldEdited ? oldEdited->id : std::string{});
#endif
                        }
                    }
                }
                if (!whole && pixels == impact.pixels.end()) continue;
                const auto add = [&](CanvasRegion region) {
                    auto damage = project(region, sample.transform);
                    if (p.artboardId) {
                        const auto* board = findArtboard(*doc, *p.artboardId);
                        if (!board) return;
                        const auto clip = as_damage(board->region);
                        damage = {std::max(damage.left, clip.left), std::max(damage.top, clip.top),
                                  std::min(damage.right, clip.right), std::min(damage.bottom, clip.bottom)};
                    }
                    if (damage.left < damage.right && damage.top < damage.bottom) result.push_back(damage);
                };
                if (!whole && !std::ranges::any_of(p.appearance.filters, [](const auto& filter) {
                        return filter.enabled && filter.opacity > 0;
                    })) {
                    for (const auto& region : pixels->regions) add(region);
                    continue;
                }
                std::visit([&](const auto& value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, RasterAsset>)
                        add({{0,0}, {value.pixels.width, value.pixels.height}});
                    else if constexpr (std::is_same_v<T, ChunkedRasterAsset>) {
                        const auto n = doc->infiniteCanvas.chunkSize;
                        for (const auto& chunk : value.chunks) add({{chunk.column*n, chunk.row*n}, {n,n}});
                    } else if constexpr (std::is_same_v<T, VideoAsset>) {
                        if (!value.frames.empty()) add({{0,0}, {value.frames.front().width, value.frames.front().height}});
                    } else if constexpr (requires { value.viewport; })
                        add({{0,0}, value.viewport});
                }, *asset);
            }
        }
        return result;
    };

    std::map<int, std::vector<StrokeDamage>> regions;
    regions.emplace(frame_, damage_at(static_cast<FrameIndex>(frame_)));
    prepared_render_ |= !regions.at(frame_).empty();
    for (const auto& [key, image] : cache_) {
        const auto [lod, column, row, frame] = key;
        auto found = regions.find(frame);
        if (found == regions.end()) found = regions.emplace(frame, damage_at(static_cast<FrameIndex>(frame))).first;
        const int size = lod >= 0 ? 512 << lod : 512 >> (-lod);
        const double x = double(column) * size, y = double(row) * size;
        if (std::ranges::any_of(found->second, [&](const auto& damage) {
                return damage.left < x+size && damage.right > x && damage.top < y+size && damage.bottom > y;
            })) prepared_tiles_.push_back(key);
    }
}
void CanvasView::refresh_change(const DocumentChange& change)
{
    if (!change.impact || prepared_impact_.lock() != change.impact) return;
    if (pending_aspect_change_) {
        const auto [before, after] = *pending_aspect_change_;
        const auto old_scale = viewport_.scale * before;
        if (std::isfinite(old_scale) && old_scale > 0 && std::isfinite(after) && after > 0) {
            const auto center = viewport_.width / 2;
            const auto point = (center - viewport_.x) / old_scale;
            viewport_.x = center - point * viewport_.scale * after;
        }
        pending_aspect_change_.reset();
    }
    for (const auto& key : prepared_tiles_) cache_.erase(key);
    prepared_tiles_.clear();
    prepared_impact_.reset();
#if CONGREGATION_LAYER_SLICE_API
    const auto prior=selected_guides_.size();
    std::erase_if(selected_guides_,[&](const auto& id) {
        return std::ranges::none_of(artwork_->document().relations.guides,[&](const auto& guide){return guide.id==id;});
    });
    if (prior!=selected_guides_.size() && guide_selection_changed) guide_selection_changed();
#endif
    if (prepared_render_ && !committing_stroke_)
        render();
}

void CanvasView::invalidate_stroke_tiles(const StrokeDamage& damage)
{
    const auto& doc = artwork_->document();
    auto region = damage;
    const auto* active = findLayer(doc, artwork_->selected());
    const bool filtered = active && std::ranges::any_of(layerProperties(*active).appearance.filters,
        [](const auto& filter) { return filter.enabled && filter.opacity > 0; });
    if (filtered || !std::isfinite(region.left) || !std::isfinite(region.top) ||
        !std::isfinite(region.right) || !std::isfinite(region.bottom)) {
        auto bounds = canvasRegion(doc);
        if (active && layerProperties(*active).artboardId)
            if (const auto* board = findArtboard(doc, *layerProperties(*active).artboardId)) bounds = board->region;
        region = {double(bounds.origin.x), double(bounds.origin.y),
                  double(bounds.origin.x) + bounds.extent.width, double(bounds.origin.y) + bounds.extent.height};
    }
    for (auto it = cache_.begin(); it != cache_.end();) {
        const auto [lod, column, row, frame] = it->first;
        const int tile = lod >= 0 ? 512 << lod : 512 >> (-lod);
        const double left = double(column) * tile, top = double(row) * tile;
        if (frame == frame_ && region.left < left + tile && region.right > left &&
            region.top < top + tile && region.bottom > top)
            it = cache_.erase(it);
        else
            ++it;
    }
}

std::optional<CanvasRegion> CanvasView::stroke_tile_region(const StrokeDamage& damage) const
{
    // A dirty canonical tile can appear anywhere in the repeated viewport.
    // Selection previews therefore cannot be clipped to the central copy.
    if (pattern_preview_) return std::nullopt;
    const auto& document = artwork_->document();
    const auto scale = viewport_.scale;
    const auto scale_x = horizontal_scale();
    if (document.canvasMode != CanvasMode::Finite || hasNonlocalFilters(document) ||
        document.extent.width <= 0 || document.extent.height <= 0 ||
        !std::isfinite(scale) || scale <= 0 || !std::isfinite(scale_x) || scale_x <= 0 ||
        !std::isfinite(damage.left) ||
        !std::isfinite(damage.top) || !std::isfinite(damage.right) || !std::isfinite(damage.bottom))
        return std::nullopt;
    const int lod = scale < 1 ? std::min(6, int(std::floor(std::log2(1 / scale))))
                              : -std::min(5, int(std::floor(std::log2(scale))));
    const int tile = lod >= 0 ? 512 << lod : 512 >> (-lod);
    const int max_column = (document.extent.width - 1) / tile;
    const int max_row = (document.extent.height - 1) / tile;
    const auto index = [tile](double value, int limit) {
        return int(std::clamp(std::floor(value / tile), 0., double(limit)));
    };
    const int left = std::max(index(damage.left, max_column), index(-viewport_.x / scale_x, max_column));
    const int top = std::max(index(damage.top, max_row), index(-viewport_.y / scale, max_row));
    const int right = std::min(index(damage.right, max_column),
                               index((viewport_.width - viewport_.x) / scale_x, max_column));
    const int bottom = std::min(index(damage.bottom, max_row),
                                index((viewport_.height - viewport_.y) / scale, max_row));
    if (right < left || bottom < top) return std::nullopt;
    const int x = left * tile, y = top * tile;
    const int x2 = int(std::min<std::int64_t>(document.extent.width, std::int64_t(right + 1) * tile));
    const int y2 = int(std::min<std::int64_t>(document.extent.height, std::int64_t(bottom + 1) * tile));
    if (x2 <= x || y2 <= y) return std::nullopt;
    return CanvasRegion{{x, y}, {x2 - x, y2 - y}};
}

void CanvasView::schedule_stroke_render()
{
    const auto damage = artwork_->take_stroke_damage();
    if (damage) schedule_damage(*damage);
}
void CanvasView::schedule_damage(const StrokeDamage& damage)
{
    if (!attached_) return;
    invalidate_stroke_tiles(damage);
    if (artwork_->stroke_active()) {
        if (!live_preview_damage_) live_preview_damage_ = damage;
        else {
            auto& total = *live_preview_damage_;
            total.left = std::min(total.left, damage.left); total.top = std::min(total.top, damage.top);
            total.right = std::max(total.right, damage.right); total.bottom = std::max(total.bottom, damage.bottom);
        }
    }
    if (!stroke_render_pending_) {
        stroke_preview_region_.reset();
        stroke_preview_unbounded_ = false;
    }
    const auto region = stroke_tile_region(damage);
    if (!region) {
        stroke_preview_unbounded_ = true;
        stroke_preview_region_.reset();
    } else if (!stroke_preview_unbounded_) {
        if (!stroke_preview_region_) stroke_preview_region_ = *region;
        else {
            const auto& prior = *stroke_preview_region_;
            const int left = std::min(prior.origin.x, region->origin.x);
            const int top = std::min(prior.origin.y, region->origin.y);
            const auto right = std::max(std::int64_t(prior.origin.x) + prior.extent.width,
                                        std::int64_t(region->origin.x) + region->extent.width);
            const auto bottom = std::max(std::int64_t(prior.origin.y) + prior.extent.height,
                                         std::int64_t(region->origin.y) + region->extent.height);
            stroke_preview_region_ = CanvasRegion{{left, top}, {int(right-left), int(bottom-top)}};
        }
    }
    if (stroke_render_pending_) return;
    stroke_render_pending_ = true;
    if (!frame_handler_ready_ || !widget_.request_frames()) {
        stroke_render_pending_ = false;
        render();
    }
}
std::optional<std::size_t> CanvasView::purge_video_cache(
    const Document& document, bool document_stroke_active) noexcept
{
    if (interaction_active() || polygon_active() || crop_active() || quick_mask_active() || document_stroke_active)
        return std::nullopt;
    return std::erase_if(cache_, [&](const auto& entry) {
        return video_cache_frame(document, std::get<3>(entry.first));
    });
}
void CanvasView::set_frame(int value)
{
    value = static_cast<int>(displayed_document_frame(value, artwork_->document().timeline.frameCount));
    if (value == frame_)
        return;
    cancel_brush_pointer();
    if (crop_) { crop_.reset();crop_saved_.reset();crop_drag_=CropDrag::None; }
    perspective_.reset();perspective_saved_.reset();perspective_drag_=-3;
    if (quick_mask_) { quick_mask_->cancel_stroke(); quick_mask_.reset(); quick_mask_dense_before_.reset(); quick_mask_tiled_before_.reset(); if (quick_mask_changed) quick_mask_changed(false); }
    clone_mask_.reset();clone_reference_.reset();clone_selection_.reset();clone_tiled_selection_.reset();
#if CONGREGATION_LAYER_SLICE_API
    scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
#endif
    // A content gesture belongs to the frame where it began. A frame switch
    // cancels it before another frame can be displayed or receive the release.
    if (artwork_->stroke_active() || polygon_active_ || (drag_ && !panning_ && !zooming_))
    {
        stroke_profile_.cancel();
        artwork_->cancel();
        drag_ = panning_ = zooming_ = selecting_ = false;
        lasso_path_.clear();
        polygon_path_.clear();
        magnetic_preview_.clear(); magnetic_anchors_.clear(); magnetic_reference_.reset(); magnetic_tiled_=false;
        polygon_active_ = false;
        if (const auto damage = artwork_->take_stroke_damage()) invalidate_stroke_tiles(*damage);
        if (clone_preview_damage_) invalidate_stroke_tiles(*clone_preview_damage_);
        clone_preview_damage_.reset();
    }
    frame_ = value;
    render();
}
std::optional<SelectionPreview> CanvasView::clone_preview() const
{
    if(!clone_mask_ || !clone_reference_ || !clone_mask_->pixels() || artwork_->recovery()!=clone_document_ || artwork_->revision()!=clone_revision_ || artwork_->selected()!=clone_selected_ ||
       artwork_->selection_mask_handle()!=clone_selection_ || artwork_->tiled_selection_handle()!=clone_tiled_selection_)return std::nullopt;
    return artwork_->clone_preview(*clone_reference_,*clone_mask_->pixels(),clone_offset_,static_cast<FrameIndex>(frame_),clone_mask_->dirty_bounds());
}
void CanvasView::render()
{
    render_stroke(std::nullopt);
    refresh_pointer();
}
void CanvasView::presentation_queued(std::chrono::steady_clock::time_point timestamp) noexcept
{
    if (stroke_profile_.active()) stroke_profile_.presentation_queued(profile_timestamp(timestamp));
}

void CanvasView::render_stroke(std::optional<CanvasRegion> document_region)
{
    if (committing_stroke_) return;
    stroke_render_pending_ = false;
    stroke_preview_region_.reset();
    stroke_preview_unbounded_ = false;
    if (!attached_ || viewport_.width <= 0 || viewport_.height <= 0)
        return;
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_pixels_) {
        if (!sequence_image_) {
            auto prepared=sequence_display_image(*sequence_pixels_,proof_preview_);
            if (!prepared) throw std::runtime_error(prepared.error());
            sequence_image_=std::move(*prepared);
        }
        ii::gui::WidgetDrawing drawing;
        const auto width=float(sequence_pixels_->width*horizontal_scale()),height=float(sequence_pixels_->height*viewport_.scale);
        drawing.panels.push_back({{float(viewport_.x),float(viewport_.y),width,height},
            editor::linear(Color::textBase),editor::linear(Color::textBase),Metric::space0});
        drawing.images.push_back({{float(viewport_.x),float(viewport_.y),width,height},sequence_image_});
        viewport_.visible_tiles=1;present_drawing(std::move(drawing),1);return;
    }
#endif
    const bool profiling = stroke_profile_.active();
    const auto profile_start = profiling ? ProfileClock::now() : ProfileClock::time_point{};
    StrokeRenderSample profile_sample;
    ii::gui::WidgetDrawing drawing;
    auto preview = artwork_->selection_preview(document_region);
    if (clone_preview_damage_) {
        invalidate_stroke_tiles(*clone_preview_damage_);
        clone_preview_damage_.reset();
    }
    if (clone_mask_) {
        preview = clone_preview();
        if (preview) {
            const auto bounds = clone_mask_->dirty_bounds();
            const auto origin = canvasOrigin(artwork_->document());
            const double left = double(origin.x) + bounds.origin.x, top = double(origin.y) + bounds.origin.y;
            clone_preview_damage_ = StrokeDamage{left, top, left + bounds.width, top + bounds.height};
            invalidate_stroke_tiles(*clone_preview_damage_);
        }
    }
    if (artwork_->stroke_active()) {
        bool available = bool(preview);
        if (stroke_preview_available_ && *stroke_preview_available_ != available) {
            if (live_preview_damage_) invalidate_stroke_tiles(*live_preview_damage_);
            if (document_region) {
                preview = artwork_->selection_preview();
                available = bool(preview);
            }
        }
        stroke_preview_available_ = available;
    } else {
        stroke_preview_available_.reset();
        live_preview_damage_.reset();
    }
    const bool needsPreview = artwork_->stroke_active() && artwork_->has_selection() && !artwork_->group_mask_selected();
    const auto& doc = needsPreview && !preview ? artwork_->committed_document() : artwork_->document();
    if (pattern_preview_ && (doc.canvasMode!=CanvasMode::Finite || !doc.artboards.empty() ||
        doc.extent.width<=0 || doc.extent.height<=0)) {
        pattern_preview_=false;
        if (pattern_preview_changed) pattern_preview_changed(false);
    }
    std::optional<FrameBitmapOverlay> overlay;
    const SelectionPreview* visible_preview=preview ? &*preview : nullptr;
#if CONGREGATION_LAYER_SLICE_API
    if(scene_3d_live_preview_) {
        if(scene_3d_stroke_current())visible_preview=&*scene_3d_live_preview_;
        else clear_scene_3d_live_preview();
    }
#endif
    if (visible_preview) {
#if CONGREGATION_LAYER_SLICE_API
        overlay.emplace(FrameBitmapOverlay{visible_preview->asset_id,visible_preview->tiles,visible_preview->layer_id});
#else
        overlay.emplace(FrameBitmapOverlay{visible_preview->asset_id,visible_preview->tiles});
#endif
    }
    const auto overlays = overlay ? std::span<const FrameBitmapOverlay>(&*overlay,1) : std::span<const FrameBitmapOverlay>{};
    const auto scale = viewport_.scale;
    const auto scale_x = horizontal_scale();
    const bool infinite = doc.canvasMode == CanvasMode::Infinite;
    const auto add_paper = [&](ii::gui::Rect paper) {
        const auto left = std::clamp(paper.x, 0.f, float(viewport_.width)),
                   top = std::clamp(paper.y, 0.f, float(viewport_.height)),
                   right = std::clamp(paper.x + paper.width, 0.f, float(viewport_.width)),
                   bottom = std::clamp(paper.y + paper.height, 0.f, float(viewport_.height));
        if (right > left && bottom > top)
            drawing.panels.push_back({{left, top, right - left, bottom - top},
                editor::linear(Color::textBase), editor::linear(Color::textBase), Metric::space0});
    };
    if (doc.artboards.empty()) {
        add_paper((infinite || pattern_preview_) ? ii::gui::Rect{0, 0, float(viewport_.width), float(viewport_.height)}
                           : ii::gui::Rect{float(viewport_.x), float(viewport_.y),
                                           float(doc.extent.width * scale_x), float(doc.extent.height * scale)});
    } else {
        for (const auto& board : doc.artboards) if (board.visible)
            add_paper({float(viewport_.x + board.region.origin.x * scale_x),
                       float(viewport_.y + board.region.origin.y * scale),
                       float(board.region.extent.width * scale_x), float(board.region.extent.height * scale)});
    }
    // The ruler is attached to the selected canvas edge, not the viewport.
    if (rulers && !infinite) {
        const auto region = artwork_->active_canvas_region();
        const auto g = canvas_ruler_geometry(viewport_.x, viewport_.y, scale_x, scale,
            region.origin.x, region.origin.y, region.extent.width, region.extent.height);
        const auto background = editor::linear(editor::workspace);
        const auto line = editor::linear(Color::materialSurfaceDenseEdge);
        const auto text = editor::linear(Color::textBody);
        const double h = Metric::size18, w = Metric::size28;
        if (g.top > 0 && g.top - h < viewport_.height && g.left < viewport_.width && g.left + g.width > 0) {
            const double left = std::max(0.0, g.left), right = std::min(viewport_.width, g.left + g.width);
            drawing.panels.push_back({{float(left), float(g.top-h), float(right-left), float(h)}, background, background});
            const double start = std::max(0.0, std::ceil((-g.left / scale_x) / g.step));
            const double end = std::min(double(region.extent.width) / g.step, (viewport_.width-g.left)/scale_x/g.step);
            for (double i = start; i <= end; ++i) {
                const float x = float(g.left + i*g.step*scale_x);
                drawing.panels.push_back({{x, float(g.top-Metric::space4), Metric::stroke1, Metric::space4}, line, line});
                drawing.texts.push_back({{x+Metric::space2, float(g.top-h), Metric::size55, Metric::textCaptionLineHeight},
                    std::to_string(static_cast<long long>(std::llround(i*g.step))), text, Metric::textCaption});
            }
        }
        if (g.left > 0 && g.left - w < viewport_.width && g.top < viewport_.height && g.top + g.height > 0) {
            const double top = std::max(0.0, g.top), bottom = std::min(viewport_.height, g.top + g.height);
            drawing.panels.push_back({{float(g.left-w), float(top), float(w), float(bottom-top)}, background, background});
            const double start = std::max(0.0, std::ceil((-g.top / scale) / g.step_y));
            const double end = std::min(double(region.extent.height) / g.step_y, (viewport_.height-g.top)/scale/g.step_y);
            for (double i = start; i <= end; ++i) {
                const float y = float(g.top + i*g.step_y*scale);
                drawing.panels.push_back({{float(g.left-Metric::space4), y, Metric::space4, Metric::stroke1}, line, line});
                drawing.texts.push_back({{float(g.left-w), y+Metric::space2, float(w-Metric::space4), Metric::textCaptionLineHeight},
                    std::to_string(static_cast<long long>(std::llround(i*g.step_y))), text, Metric::textCaption});
            }
        }
    }
    const int lod = scale < 1 ? std::min(6, int(std::floor(std::log2(1 / scale))))
                              : -std::min(5, int(std::floor(std::log2(scale))));
    const int tile = lod >= 0 ? 512 << lod : 512 >> (-lod);
    const auto cell = [tile](double position)
    {
        const double bound = std::numeric_limits<int>::max() / tile - 1;
        return int(std::clamp(std::floor(position), -bound, bound));
    };
    const int left = infinite ? cell(-viewport_.x / scale_x / tile)
                              : std::clamp(cell(-viewport_.x / scale_x / tile), 0,
                                           std::max(0, (doc.extent.width - 1) / tile));
    const int top = infinite ? cell(-viewport_.y / scale / tile)
                             : std::clamp(cell(-viewport_.y / scale / tile), 0,
                                          std::max(0, (doc.extent.height - 1) / tile));
    const int right = infinite ? cell((viewport_.width - viewport_.x) / scale_x / tile)
                               : std::min((doc.extent.width - 1) / tile,
                                          cell((viewport_.width - viewport_.x) / scale_x / tile));
    const int bottom = infinite ? cell((viewport_.height - viewport_.y) / scale / tile)
                                : std::min((doc.extent.height - 1) / tile,
                                           cell((viewport_.height - viewport_.y) / scale / tile));
    const auto batch_size = canvas_composition_batch_size(doc.layers.size());
    std::vector<FrameRenderTileRequest> requests;
    std::array<CanvasTileKey, canvas_composition_max_tiles> keys;
    std::array<std::size_t, canvas_composition_max_tiles> image_positions;
    const auto compose = [&] {
        if (requests.empty()) return;
        const auto started = profiling ? ProfileClock::now() : ProfileClock::time_point{};
        auto result = renderFrameTiles(doc, frame_, requests, overlays);
        if (profiling) profile_sample.composition_us += profile_elapsed(started);
        if (!result.ok()) throw std::runtime_error(result.message);
        if (result.tiles.size() != requests.size())
            throw std::runtime_error("canvas composition returned the wrong number of tiles");
        ++viewport_.composition_batches;
        for (std::size_t i = 0; i < requests.size(); ++i) {
            const auto conversion_started = profiling ? ProfileClock::now() : ProfileClock::time_point{};
            auto& pixels=result.tiles[i].pixels;
            if (proof_preview_ && (proof_preview_->proof_colors || proof_preview_->gamut_warning)) {
                const auto& settings=*proof_preview_;
                auto converted=ProofPreview{}.execute({std::uint32_t(pixels.width),std::uint32_t(pixels.height),pixels.pixels,
                    settings.source_profile,settings.display_profile,settings.proof_profile,settings.proof_colors,
                    settings.gamut_warning,settings.warning_argb,settings.warning_opacity,settings.maximum_pixels,
                    settings.maximum_profile_bytes,settings.display_intent,settings.proof_intent,settings.black_point_compensation,
                    settings.mode,settings.vision_matrix,settings.legacy_mac_gamma,
                    settings.monitor_profile ? &*settings.monitor_profile : nullptr});
                if (!converted) throw std::runtime_error(converted.error());
                pixels.pixels=std::move(*converted);
            }
            auto [found, inserted] = cache_.emplace(keys[i], image(pixels));
            if (profiling) {
                profile_sample.conversion_us += profile_elapsed(conversion_started);
                ++profile_sample.composed_tiles;
                profile_sample.converted_pixels += result.tiles[i].pixels.pixels.size();
            }
            drawing.images[image_positions[i]].image = found->second;
            if (inserted) ++viewport_.uploads;
        }
        requests.clear();
    };
    viewport_.visible_tiles = 0;
    std::set<CanvasTileKey> pattern_visible;
    if (pattern_preview_ && !infinite && doc.artboards.empty()) {
        // One bounded viewport-sized raster avoids creating millions of
        // native image layers for a tiny repeating canvas. Source tiles are
        // composed once and sampled in the same document coordinate space.
        constexpr int max_axis=2048;
        constexpr std::size_t max_source_tiles=256;
        const int output_width=int(std::ceil(std::clamp(viewport_.width,1.,double(max_axis))));
        const int output_height=int(std::ceil(std::clamp(viewport_.height,1.,double(max_axis))));
        std::vector<double> xs(static_cast<std::size_t>(output_width));
        std::vector<double> ys(static_cast<std::size_t>(output_height));
        std::set<int> columns,rows;
        for (int x=0;x<output_width;++x) {
            const auto value=periodic_coordinate(((x+.5)*viewport_.width/output_width-viewport_.x)/scale_x,doc.extent.width);
            if (!value) throw std::runtime_error("Invalid pattern viewport");
            xs[std::size_t(x)]=*value;columns.insert(int(*value)/tile);
        }
        for (int y=0;y<output_height;++y) {
            const auto value=periodic_coordinate(((y+.5)*viewport_.height/output_height-viewport_.y)/scale,doc.extent.height);
            if (!value) throw std::runtime_error("Invalid pattern viewport");
            ys[std::size_t(y)]=*value;rows.insert(int(*value)/tile);
        }
        if (rows.empty() || columns.size()>max_source_tiles/rows.size())
            throw std::runtime_error("Pattern preview exceeds the visible tile budget");
        for (const auto row:rows) for (const auto column:columns) {
            const CanvasTileKey key{lod,column,row,frame_};pattern_visible.insert(key);
            auto found=cache_.find(key);
            const int x=column*tile,y=row*tile,w=std::min(tile,doc.extent.width-x),h=std::min(tile,doc.extent.height-y);
            drawing.images.push_back({{},found==cache_.end() ? nullptr : found->second});
            if (found==cache_.end()) {
                const auto index=requests.size();keys[index]=key;image_positions[index]=drawing.images.size()-1;
                requests.push_back({{{x,y},{w,h}},{std::max(1,w >> std::max(0,lod)),
                    std::max(1,h >> std::max(0,lod))},RasterSampling::Smooth});
                if (requests.size()==batch_size) compose();
            }
        }
        compose();
        std::vector<std::uint8_t> rgba(std::size_t(output_width)*std::size_t(output_height)*4);
        for (int y=0;y<output_height;++y) for (int x=0;x<output_width;++x) {
            const auto px=xs[std::size_t(x)],py=ys[std::size_t(y)];
            const int column=int(px)/tile,row=int(py)/tile;
            const auto found=cache_.find(CanvasTileKey{lod,column,row,frame_});
            if (found==cache_.end() || !found->second) throw std::runtime_error("Pattern source tile is unavailable");
            const auto& image=*found->second;
            const int x0=column*tile,y0=row*tile,w=std::min(tile,doc.extent.width-x0),h=std::min(tile,doc.extent.height-y0);
            const auto ix=std::min(image.width()-1,std::uint32_t((px-x0)*image.width()/w));
            const auto iy=std::min(image.height()-1,std::uint32_t((py-y0)*image.height()/h));
            const auto source=(std::size_t(iy)*image.width()+ix)*4;
            const auto destination=(std::size_t(y)*output_width+x)*4;
            std::copy_n(image.rgba().data()+source,4,rgba.data()+destination);
        }
        drawing.images.clear();
        drawing.images.push_back({{0,0,float(viewport_.width),float(viewport_.height)},
            take(ii::gui::rgba_image(output_width,output_height,std::move(rgba)))});
        viewport_.visible_tiles=1;
    } else for (int row = top; row <= bottom; ++row)
        for (int column = left; column <= right; ++column)
        {
            const auto key = std::tuple{lod, column, row, frame_};
            auto found = cache_.find(key);
            const int x = column * tile, y = row * tile,
                      w = infinite ? tile : std::min(tile, doc.extent.width - x),
                      h = infinite ? tile : std::min(tile, doc.extent.height - y);
            drawing.images.push_back(
                {{float(viewport_.x + x * scale_x), float(viewport_.y + y * scale), float(w * scale_x),
                  float(h * scale)},
                 found == cache_.end() ? nullptr : found->second});
            if (found == cache_.end())
            {
                const auto index = requests.size();
                keys[index] = key;
                image_positions[index] = drawing.images.size() - 1;
                requests.push_back({{{x, y}, {w, h}},
                                    {std::max(1, w >> std::max(0, lod)),
                                     std::max(1, h >> std::max(0, lod))},
                                    RasterSampling::Smooth});
                if (requests.size() == batch_size) compose();
            }
            ++viewport_.visible_tiles;
        }
    compose();
    if (artboard_names_visible && extras && !quick_mask_ && !artwork_->recovery().empty()) {
        for (const auto& board:doc.artboards) {
            if (!board.visible || board.name.empty()) continue;
            const double x=viewport_.x+board.region.origin.x*scale_x;
            const double y=viewport_.y+board.region.origin.y*scale-Metric::textCaptionLineHeight-Metric::space2;
            const double width=board.region.extent.width*scale_x;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || width<=0 ||
                x>=viewport_.width || x+width<=0 || y>=viewport_.height || y+Metric::textCaptionLineHeight<=0) continue;
            ii::gui::TextRun label{.bounds={float(x),float(y),float(width),Metric::textCaptionLineHeight},
                .text=board.name,.color=editor::linear(Color::textBody),.font_size=Metric::textCaption,
                .line_height=Metric::textCaptionLineHeight,.elide_right=true,
                .clip=ii::gui::Rect{0,0,float(viewport_.width),float(viewport_.height)}};
            drawing.texts.push_back(std::move(label));
        }
    }
    if (drag_ && !panning_ && !zooming_ && !quick_mask_ && extras && smart_guides_visible &&
        smart_guide_snapshot_ && smart_guide_snapshot_->revision==artwork_->revision() &&
        smart_guide_snapshot_->frame==frame_) {
        const auto point=snap_preview_.value_or(world(last_.x,last_.y));
        std::array<double,3> x{},y{};bool supported=false;
        if (selecting_ && smart_guide_snapshot_->moving) {
            const auto& bounds=*smart_guide_snapshot_->moving;
            const double dx=point.x-down_.x,dy=point.y-down_.y;
            x={bounds.left+dx,(bounds.left+bounds.right)/2+dx,bounds.right+dx};
            y={bounds.top+dy,(bounds.top+bounds.bottom)/2+dy,bounds.bottom+dy};
            if (!smart_guide_bypass_) {
                if (const auto correction=snapped_translation(x,y)) {
                    for (auto& value:x) value+=correction->x;
                    for (auto& value:y) value+=correction->y;
                }
            }
            supported=true;
        } else if (snap_point_tool(tool)) {
            auto left=std::min(down_.x,point.x),right=std::max(down_.x,point.x);
            auto top=std::min(down_.y,point.y),bottom=std::max(down_.y,point.y);
            if (tool=="rectangle" || tool=="ellipse") {
                auto options=polygon_options;options.regular=options.regular || polygon_regular_preview_;
                if (const auto bounds=polygon_bounds(down_,point,options)) {
                    left=bounds->left;right=bounds->left+bounds->width;
                    top=bounds->top;bottom=bounds->top+bounds->height;
                }
            }
            x={left,(left+right)/2,right};y={top,(top+bottom)/2,bottom};supported=true;
        }
        if (supported) {
            const auto& targets=smart_guide_snapshot_->targets;
            const auto budget=3*(targets.x.size()+targets.y.size())+3;
            const auto lines=resolve_smart_guides({{x,targets.x,scale_x},{y,targets.y,scale},Metric::stroke1,budget});
            if (lines && (lines->vertical || lines->horizontal)) {
                const auto color=Color::purple;
                const auto swatch=take(ii::gui::rgba_image(1,1,{std::uint8_t(std::lround(color.red*255)),
                    std::uint8_t(std::lround(color.green*255)),std::uint8_t(std::lround(color.blue*255)),
                    std::uint8_t(std::lround(color.alpha*255))}));
                if (lines->vertical) {
                    const auto position=viewport_.x+*lines->vertical*scale_x;
                    if (position>=0 && position<viewport_.width)
                        drawing.images.push_back({{float(position),0,Metric::stroke1,float(viewport_.height)},swatch});
                }
                if (lines->horizontal) {
                    const auto position=viewport_.y+*lines->horizontal*scale;
                    if (position>=0 && position<viewport_.height)
                        drawing.images.push_back({{0,float(position),float(viewport_.width),Metric::stroke1},swatch});
                }
            }
        }
    }
    if (drag_ && !panning_ && !zooming_ && tool != "lasso" && tool != "polygon-lasso" && tool != "gradient" && tool != "polygon" && tool != "crop" && tool != "perspective-crop" && !artwork_->stroke_active() && !quick_mask_)
    {
        const auto to = snap_preview_.value_or(world(last_.x, last_.y));
        auto left=std::min(down_.x,to.x),top=std::min(down_.y,to.y),width=std::abs(down_.x-to.x),height=std::abs(down_.y-to.y);
        if(tool=="rectangle" || tool=="ellipse") {auto options=polygon_options;options.regular=options.regular || polygon_regular_preview_;if(auto bounds=polygon_bounds(down_,to,options)){left=bounds->left;top=bounds->top;width=bounds->width;height=bounds->height;}}
        const auto x = viewport_.x + left * scale_x, y = viewport_.y + top * scale,
                   w = std::max<double>(Metric::stroke1,width * scale_x), h = std::max<double>(Metric::stroke1,height * scale);
        static const auto blue = []
        {
            const auto c = Color::blue;
            return take(ii::gui::rgba_image(1, 1,
                                            {std::uint8_t(std::lround(c.red * 255)),
                                             std::uint8_t(std::lround(c.green * 255)),
                                             std::uint8_t(std::lround(c.blue * 255)),
                                             std::uint8_t(std::lround(c.alpha * 255))}));
        }();
        for (auto r :
             {ii::gui::Rect{float(x), float(y), float(w), Metric::stroke1},
              ii::gui::Rect{float(x), float(y + h - Metric::stroke1), float(w), Metric::stroke1},
              ii::gui::Rect{float(x), float(y), Metric::stroke1, float(h)},
              ii::gui::Rect{float(x + w - Metric::stroke1), float(y), Metric::stroke1, float(h)}})
        {
            const auto left = std::max(0.f, r.x), top = std::max(0.f, r.y),
                       right = std::min(float(viewport_.width), r.x + r.width),
                       bottom = std::min(float(viewport_.height), r.y + r.height);
            if (right > left && bottom > top)
                drawing.images.push_back({{left, top, right - left, bottom - top}, blue});
        }
    }
    if (crop_ && tool == "crop") {
        const auto c=Color::blue;
        const auto swatch=take(ii::gui::rgba_image(1,1,{std::uint8_t(std::lround(c.red*255)),std::uint8_t(std::lround(c.green*255)),std::uint8_t(std::lround(c.blue*255)),std::uint8_t(std::lround(c.alpha*255))}));
        const float left=float(viewport_.x+crop_->left*scale_x),top=float(viewport_.y+crop_->top*scale);
        const float right=float(viewport_.x+crop_->right*scale_x),bottom=float(viewport_.y+crop_->bottom*scale);
        const float handle=Metric::space6,stroke=Metric::stroke1;
        const auto draw=[&](ii::gui::Rect r) {const auto x=std::max(0.f,r.x),y=std::max(0.f,r.y),x2=std::min(float(viewport_.width),r.x+r.width),y2=std::min(float(viewport_.height),r.y+r.height);if(x2>x&&y2>y)drawing.images.push_back({{x,y,x2-x,y2-y},swatch});};
        draw({left,top,std::max(0.f,right-left),stroke});draw({left,bottom,std::max(0.f,right-left),stroke});
        draw({left,top,stroke,std::max(0.f,bottom-top)});draw({right,top,stroke,std::max(0.f,bottom-top)});
        for(auto [x,y]:std::array<std::pair<float,float>,4>{{{left,top},{right,top},{right,bottom},{left,bottom}}})
            draw({x-handle/2,y-handle/2,handle,handle});
    }
    auto preview_path = lasso_path_;
    if (polygon_active_ && (tool == "polygon-lasso" || tool == "magnetic-lasso")) {
        preview_path = polygon_path_;
        if (tool == "magnetic-lasso") {
            if (magnetic_preview_.size() > 1) preview_path.insert(preview_path.end(), magnetic_preview_.begin()+1, magnetic_preview_.end());
        } else preview_path.push_back(polygon_cursor_);
    } else if (drag_ && tool == "gradient" && !panning_ && !zooming_) {
        preview_path = {down_, world(last_.x, last_.y)};
    } else if (drag_ && tool == "polygon" && !panning_ && !zooming_) {
        preview_path.clear();
        auto options=polygon_options;options.regular=options.regular || polygon_regular_preview_;
        if(auto bounds=polygon_bounds(down_,snap_preview_.value_or(world(last_.x,last_.y)),options)) {preview_path=polygon_points(*bounds,options);if(!preview_path.empty())preview_path.push_back(preview_path.front());}
    } else if (perspective_ && tool == "perspective-crop") {
        preview_path.assign(perspective_->begin(),perspective_->end());preview_path.push_back(perspective_->front());
    }
    if (((drag_ && (tool == "lasso" || tool == "gradient" || tool == "polygon")) || (polygon_active_ && (tool == "polygon-lasso" || tool == "magnetic-lasso")) || (perspective_ && tool == "perspective-crop")) && preview_path.size() > 1)
    {
        const int w = int(std::ceil(std::clamp(viewport_.width, 1., 2048.)));
        const int h = int(std::ceil(std::clamp(viewport_.height, 1., 2048.)));
        std::vector<std::uint8_t> rgba(std::size_t(w) * h * 4, 0);
        const auto color = Color::blue;
        const auto plot = [&](int x, int y) {
            auto* p = rgba.data() + (std::size_t(y) * w + x) * 4;
            p[0] = std::uint8_t(std::lround(color.red * 255));
            p[1] = std::uint8_t(std::lround(color.green * 255));
            p[2] = std::uint8_t(std::lround(color.blue * 255));
            p[3] = std::uint8_t(std::lround(color.alpha * 255));
        };
        for (std::size_t i = 1; i < preview_path.size(); ++i) {
            const auto& a = preview_path[i-1]; const auto& b = preview_path[i];
            const double x = viewport_.x + a.x * scale_x, y = viewport_.y + a.y * scale;
            const double dx = (b.x - a.x) * scale_x, dy = (b.y - a.y) * scale;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dx) || !std::isfinite(dy)) continue;
            double lo = 0, hi = 1;
            const auto clip = [&](double p, double q) {
                if (p == 0) return q >= 0;
                const auto t = q / p;
                if (p < 0) lo = std::max(lo, t); else hi = std::min(hi, t);
                return lo <= hi;
            };
            if (!clip(-dx, x) || !clip(dx, viewport_.width - x) ||
                !clip(-dy, y) || !clip(dy, viewport_.height - y)) continue;
            const auto px = [&](double n) { return std::clamp(int(std::floor(std::clamp(n, 0., viewport_.width) / viewport_.width * w)), 0, w - 1); };
            const auto py = [&](double n) { return std::clamp(int(std::floor(std::clamp(n, 0., viewport_.height) / viewport_.height * h)), 0, h - 1); };
            int x0 = px(x + lo * dx), y0 = py(y + lo * dy), x1 = px(x + hi * dx), y1 = py(y + hi * dy);
            const int ddx = std::abs(x1-x0), ddy = -std::abs(y1-y0), stepx = x0<x1 ? 1 : -1, stepy = y0<y1 ? 1 : -1;
            int error = ddx + ddy;
            for (;;) {
                plot(x0,y0); if (x0==x1 && y0==y1) break;
                const int twice = 2*error;
                if (twice >= ddy) { error += ddy; x0 += stepx; }
                if (twice <= ddx) { error += ddx; y0 += stepy; }
            }
        }
        drawing.images.push_back({{0, 0, float(viewport_.width), float(viewport_.height)},
                                  take(ii::gui::rgba_image(w, h, std::move(rgba)))});
    }
    if (perspective_ && tool == "perspective-crop") {
        const auto c=Color::blue;
        const auto swatch=take(ii::gui::rgba_image(1,1,{std::uint8_t(std::lround(c.red*255)),std::uint8_t(std::lround(c.green*255)),std::uint8_t(std::lround(c.blue*255)),std::uint8_t(std::lround(c.alpha*255))}));
        const float side=Metric::space6;
        for (const auto& p:*perspective_) {
            const float x=float(viewport_.x+p.x*scale_x)-side/2,y=float(viewport_.y+p.y*scale)-side/2;
            const float left=std::max(0.f,x),top=std::max(0.f,y),right=std::min(float(viewport_.width),x+side),bottom=std::min(float(viewport_.height),y+side);
            if(right>left && bottom>top)drawing.images.push_back({{left,top,right-left,bottom-top},swatch});
        }
    }
    if (quick_mask_)
    {
        const auto origin = canvasOrigin(doc); const auto color = Color::redOverlay;
        const int w=int(std::ceil(std::clamp(viewport_.width,1.,2048.)));
        const int h=int(std::ceil(std::clamp(viewport_.height,1.,2048.)));
        std::vector<std::uint8_t> rgba(std::size_t(w)*h*4,0);
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            const auto point=unreflected_world((x+.5)*viewport_.width/w,(y+.5)*viewport_.height/h);
            const double mx=point.x-origin.x,my=point.y-origin.y;
            if(!std::isfinite(mx)||!std::isfinite(my)||mx<0||my<0||mx>=doc.extent.width||my>=doc.extent.height)continue;
            const auto coverage=quick_mask_->tiled() ? quick_mask_->coverage(int(std::floor(point.x)),int(std::floor(point.y))) :
                quick_mask_->coverage(int(std::floor(mx)),int(std::floor(my)));
            auto* p=rgba.data()+(std::size_t(y)*w+x)*4;
            p[0]=std::uint8_t(std::lround(color.red*255));p[1]=std::uint8_t(std::lround(color.green*255));p[2]=std::uint8_t(std::lround(color.blue*255));
            p[3]=std::uint8_t(std::lround((255-coverage)*color.alpha));
        }
        drawing.images.push_back({{0,0,float(viewport_.width),float(viewport_.height)},take(ii::gui::rgba_image(w,h,std::move(rgba)))});
        outline_key_.reset();outline_image_.reset();
    }
    else if (auto selection=artwork_->selection_mask_handle(); extras && selection_edges && (selection || artwork_->tiled_selection_handle()))
    {
        const auto tiled=artwork_->tiled_selection_handle();
        const auto origin=canvasOrigin(doc);
        const OutlineKey next{selection,tiled,viewport_.x,viewport_.y,viewport_.scale,scale_x,viewport_.width,viewport_.height,origin.x,origin.y};
        if (!outline_key_ || *outline_key_!=next || !outline_image_)
        {
            const int w=int(std::ceil(std::clamp(viewport_.width,1.,2048.)));
            const int h=int(std::ceil(std::clamp(viewport_.height,1.,2048.)));
            std::vector<std::uint8_t> rgba(std::size_t(w)*h*4,0);
            const auto inside=[&](double x,double y) {
                const auto p=unreflected_world(x,y);
                if(tiled) {
                    if(!std::isfinite(p.x)||!std::isfinite(p.y)||p.x<std::numeric_limits<std::int32_t>::min()||p.y<std::numeric_limits<std::int32_t>::min()||
                       p.x>=double(std::numeric_limits<std::int32_t>::max())+1 || p.y>=double(std::numeric_limits<std::int32_t>::max())+1) return false;
                    return tiled->coverage(std::int32_t(std::floor(p.x)),std::int32_t(std::floor(p.y)))!=0;
                }
                const double mx=p.x-origin.x,my=p.y-origin.y;
                return std::isfinite(mx)&&std::isfinite(my)&&mx>=0&&my>=0&&mx<selection->extent.width&&my<selection->extent.height &&
                    selection->alpha[std::size_t(my)*selection->extent.width+std::size_t(mx)]!=0;
            };
            const auto color=Color::blue;
            for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
                const double sx=(x+.5)*viewport_.width/w,sy=(y+.5)*viewport_.height/h;
                if(inside(sx,sy) && (!inside(sx-viewport_.width/w,sy) || !inside(sx+viewport_.width/w,sy) ||
                    !inside(sx,sy-viewport_.height/h) || !inside(sx,sy+viewport_.height/h))) {
                    auto* pixel=rgba.data()+(std::size_t(y)*w+x)*4;
                    pixel[0]=std::uint8_t(std::lround(color.red*255));pixel[1]=std::uint8_t(std::lround(color.green*255));
                    pixel[2]=std::uint8_t(std::lround(color.blue*255));pixel[3]=std::uint8_t(std::lround(color.alpha*255));
                }
            }
            auto image=take(ii::gui::rgba_image(w,h,std::move(rgba)));
            outline_image_=std::move(image);outline_key_=next;
        }
        drawing.images.push_back({{0,0,float(viewport_.width),float(viewport_.height)},outline_image_});
    } else { outline_key_.reset(); outline_image_.reset(); }
    if (layer_edges && extras && !quick_mask_ && !artwork_->recovery().empty() && frame_ >= 0) {
        const auto selected=artwork_->selected_layers();
        const auto revision=artwork_->revision(), generation=artwork_->history_generation();
        if (!layer_edge_snapshot_ || layer_edge_snapshot_->revision!=revision ||
            layer_edge_snapshot_->generation!=generation || layer_edge_snapshot_->frame!=frame_ ||
            layer_edge_snapshot_->selected!=selected) {
            LayerEdgeSnapshot snapshot{revision,generation,frame_,selected};
            const auto search=documentViewRegion(doc);
            const auto pixels=search.extent.width>0 && search.extent.height>0 ?
                std::uint64_t(search.extent.width)*std::uint64_t(search.extent.height) : 0;
            std::uint64_t remaining=artwork_->history_budget();
            for (const auto& id:selected) {
                auto bounds=try_unclipped_layer_bounds(doc,id,static_cast<FrameIndex>(frame_),remaining);
                if (!bounds) {
                    if (!pixels || pixels>remaining || pixels>std::numeric_limits<std::size_t>::max()) {
                        snapshot.error="Layer edges exceed the display work budget";break;
                    }
                    remaining-=pixels;
                    bounds=selected_layer_content_bounds(doc,id,static_cast<FrameIndex>(frame_),search,std::size_t(pixels));
                }
                if (!bounds->ok()) {snapshot.error=bounds->error;break;}
                if (bounds->bounds) snapshot.bounds.push_back(*bounds->bounds);
            }
            layer_edge_snapshot_=std::move(snapshot);
        }
        auto& snapshot=*layer_edge_snapshot_;
        if (!snapshot.error.empty() && !snapshot.reported) {snapshot.reported=true;report_error(snapshot.error);}
        const auto color=editor::linear(Color::blue);
        for (const auto& region:snapshot.bounds) {
            const auto x0=viewport_.x+region.origin.x*scale_x;
            const auto y0=viewport_.y+region.origin.y*scale;
            const auto x1=viewport_.x+(double(region.origin.x)+region.extent.width)*scale_x;
            const auto y1=viewport_.y+(double(region.origin.y)+region.extent.height)*scale;
            const auto left=std::max(0.,x0),right=std::min(viewport_.width,x1);
            const auto top=std::max(0.,y0),bottom=std::min(viewport_.height,y1);
            if (right>left) {
                if (y0>=0 && y0<viewport_.height) drawing.panels.push_back({{float(left),float(y0),float(right-left),Metric::stroke1},color,color});
                if (y1>=0 && y1<viewport_.height) drawing.panels.push_back({{float(left),float(y1),float(right-left),Metric::stroke1},color,color});
            }
            if (bottom>top) {
                if (x0>=0 && x0<viewport_.width) drawing.panels.push_back({{float(x0),float(top),Metric::stroke1,float(bottom-top)},color,color});
                if (x1>=0 && x1<viewport_.width) drawing.panels.push_back({{float(x1),float(top),Metric::stroke1,float(bottom-top)},color,color});
            }
        }
    } else layer_edge_snapshot_.reset();
    if (grid && extras)
    {
        const auto color = editor::linear(Color::materialSurfaceDenseEdge);
        const auto step_x = std::max<double>(Metric::gridMinimumStep, Metric::gridDocumentStep * scale_x);
        const auto step_y = std::max<double>(Metric::gridMinimumStep, Metric::gridDocumentStep * scale);
        for (double x = std::fmod(viewport_.x, step_x); x < viewport_.width; x += step_x)
            drawing.panels.push_back(
                {{float(x), 0, Metric::stroke1, float(viewport_.height)}, color, color});
        for (double y = std::fmod(viewport_.y, step_y); y < viewport_.height; y += step_y)
            drawing.panels.push_back(
                {{0, float(y), float(viewport_.width), Metric::stroke1}, color, color});
    }
    if (pixel_grid && extras && !quick_mask_ && !artwork_->recovery().empty() &&
        scale_x>=Metric::gridMinimumStep && scale>=Metric::gridMinimumStep) {
        // At this zoom each iteration advances at least one visible token-sized
        // spacing, so even an infinite canvas remains bounded by the viewport.
        const auto region=documentViewRegion(doc);
        const auto left=pattern_preview_ ? 0. : std::max(0.,viewport_.x+region.origin.x*scale_x);
        const auto right=pattern_preview_ ? viewport_.width : std::min(viewport_.width,viewport_.x+(double(region.origin.x)+region.extent.width)*scale_x);
        const auto top=pattern_preview_ ? 0. : std::max(0.,viewport_.y+region.origin.y*scale);
        const auto bottom=pattern_preview_ ? viewport_.height : std::min(viewport_.height,viewport_.y+(double(region.origin.y)+region.extent.height)*scale);
        const auto color=editor::linear(Color::materialSurfaceDenseEdge);
        if (right>left && bottom>top) {
            const auto first_x=viewport_.x+std::ceil((left-viewport_.x)/scale_x)*scale_x;
            const auto first_y=viewport_.y+std::ceil((top-viewport_.y)/scale)*scale;
            const auto maximum_x=std::ceil((right-left)/scale_x)+2;
            const auto maximum_y=std::ceil((bottom-top)/scale)+2;
            for (auto x=first_x,n=0.;std::isfinite(x) && x<right && n<maximum_x && x+scale_x>x;x+=scale_x,++n)
                drawing.panels.push_back({{float(x),float(top),Metric::stroke1,float(bottom-top)},color,color});
            for (auto y=first_y,n=0.;std::isfinite(y) && y<bottom && n<maximum_y && y+scale>y;y+=scale,++n)
                drawing.panels.push_back({{float(left),float(y),float(right-left),Metric::stroke1},color,color});
        }
    }
#if CONGREGATION_LAYER_SLICE_API
    if (document_notes_visible && extras && !quick_mask_ && !artwork_->recovery().empty()) {
        const auto side=Metric::size18;
        const auto image=[](ii::gui::WidgetColor color) {
            return take(ii::gui::rgba_image(1,1,{std::uint8_t(std::lround(color.red*255)),
                std::uint8_t(std::lround(color.green*255)),std::uint8_t(std::lround(color.blue*255)),
                std::uint8_t(std::lround(color.alpha*255))}));
        };
        const auto edge=image(Color::materialSurfaceDenseEdge),fallback=image(Color::blue);
        for (const auto &note:doc.notes) {
            const double x=viewport_.x+note.x*scale_x,y=viewport_.y+note.y*scale;
            if (!std::isfinite(x) || !std::isfinite(y) || x>=viewport_.width || y>=viewport_.height ||
                x+side<=0 || y+side<=0) continue;
            const auto argb=note.iconArgb;
            const auto fill=argb ? image(ii::gui::WidgetColor{double((*argb>>16)&255)/255.,
                double((*argb>>8)&255)/255.,double(*argb&255)/255.,1.}) : fallback;
            // Images after the tile range are published on the canvas overlay,
            // never composited into the document, export or print pixels.
            drawing.images.push_back({{float(x),float(y),side,side},edge});
            drawing.images.push_back({{float(x+Metric::stroke1),float(y+Metric::stroke1),
                side-2*Metric::stroke1,side-2*Metric::stroke1},fill});
        }
    }
    if (count_visible && extras && !quick_mask_ && !artwork_->recovery().empty()) {
        for (const auto& group:doc.countGroups) {
            if (!group.visible || group.markers.empty()) continue;
            const auto argb=group.colorArgb;
            const ii::gui::WidgetColor color{double((argb>>16)&255)/255.,double((argb>>8)&255)/255.,
                                              double(argb&255)/255.,1.};
            auto swatch=take(ii::gui::rgba_image(1,1,{std::uint8_t((argb>>16)&255),std::uint8_t((argb>>8)&255),
                                                       std::uint8_t(argb&255),255}));
            const auto side=float(group.markerSize),font=float(group.labelSize);
            for (std::size_t i=0;i<group.markers.size();++i) {
                const auto& marker=group.markers[i];
                const double x=viewport_.x+marker.x*scale_x,y=viewport_.y+marker.y*scale;
                if (!std::isfinite(x) || !std::isfinite(y) || x>=viewport_.width || y>=viewport_.height ||
                    x+side+font*8<=0 || y+std::max(side,font)<=0) continue;
                // Markers and numbering are document-owned overlay data. They
                // never enter composited, exported or printed raster pixels.
                drawing.images.push_back({{float(x-side/2),float(y-side/2),side,side},swatch});
                ii::gui::TextRun label{.bounds={float(x+side),float(y-font/2),font*8,font*1.25f},
                    .text=std::to_string(i+1),.color=editor::linear(color),.font_size=font,.line_height=font*1.25f,
                    .clip=ii::gui::Rect{0,0,float(viewport_.width),float(viewport_.height)}};
                drawing.texts.push_back(std::move(label));
            }
        }
    }
    if (target_path && extras && !quick_mask_ && doc.workPathAssetId) {
        if (const auto* path=findVectorAsset(doc,*doc.workPathAssetId)) {
            const int w=int(std::ceil(std::clamp(viewport_.width,1.,2048.)));
            const int h=int(std::ceil(std::clamp(viewport_.height,1.,2048.)));
            const auto color=Color::blue;
            const std::array<std::uint8_t,4> rgba{
                std::uint8_t(std::lround(color.red*255)),std::uint8_t(std::lround(color.green*255)),
                std::uint8_t(std::lround(color.blue*255)),std::uint8_t(std::lround(color.alpha*255))};
            auto overlay=work_path_overlay({*path,doc.workPathOrigin,doc.workPathTransform,viewport_.x,viewport_.y,scale_x,scale,
                viewport_.width,viewport_.height,w,h,rgba,artwork_->history_budget()/4});
            if (overlay) {
                work_path_overlay_error_.reset();
                drawing.images.push_back({{0,0,float(viewport_.width),float(viewport_.height)},
                    take(ii::gui::rgba_image(w,h,std::move(*overlay)))});
            } else if (work_path_overlay_error_!=overlay.error()) {
                work_path_overlay_error_=overlay.error();report_error(overlay.error());
            }
        }
    } else work_path_overlay_error_.reset();
    if (slices && extras && !quick_mask_ && !artwork_->recovery().empty() && doc.canvasMode==CanvasMode::Finite) {
        const auto revision=artwork_->revision(), generation=artwork_->history_generation();
        if (!slice_geometry_ || slice_geometry_->revision!=revision || slice_geometry_->generation!=generation) {
            auto geometry=derive_layer_slices(artwork_->document(),layer_slice_work_budget(artwork_->history_budget()));
            slice_geometry_=SliceGeometrySnapshot{revision,generation,std::move(geometry),false};
        }
        if (!slice_geometry_->value) {
            if (!slice_geometry_->reported) { slice_geometry_->reported=true; report_error(slice_geometry_->value.error()); }
        } else {
            // present_drawing reflects the complete drawing exactly once.
            const auto outline=make_slice_overlay({*slice_geometry_->value,viewport_.x,viewport_.y,
                viewport_.width,viewport_.height,scale_x,scale,false,
                artwork_->history_budget()/sizeof(SliceOverlayLine)});
            if (!outline) {
                if (!slice_geometry_->reported) { slice_geometry_->reported=true; report_error(std::string(outline.error())); }
            } else for (const auto& line:*outline) {
                const auto color=editor::linear(line.automatic ? Color::materialSurfaceDenseEdge : Color::blue);
                const bool horizontal=line.y1==line.y2;
                const ii::gui::Rect rectangle{float(line.x1),float(line.y1),
                    horizontal ? float(line.x2-line.x1) : Metric::stroke1,
                    horizontal ? Metric::stroke1 : float(line.y2-line.y1)};
                drawing.panels.push_back({rectangle,color,color});
            }
        }
    }
    if (guides_visible && extras && !quick_mask_ && !artwork_->recovery().empty()) {
        const auto draw_guide=[&](const DocumentGuide& guide,double position,bool selected) {
            if (guide.artboardId.empty() ? !canvas_guides_visible : !artboard_guides_visible) return;
            auto region=documentViewRegion(doc);
            if (!guide.artboardId.empty()) {
                const auto* board=findArtboard(doc,guide.artboardId);
                if (!board || !board->visible) return;
                region=board->region;
                position+=guide.orientation==GuideOrientation::Vertical ? region.origin.x : region.origin.y;
            }
            if (!std::isfinite(position) || region.extent.width<=0 || region.extent.height<=0) return;
            const auto color=editor::linear(selected ? Color::blue : Color::blueOverlay);
            if (guide.orientation==GuideOrientation::Vertical) {
                if (position<region.origin.x || position>double(region.origin.x)+region.extent.width) return;
                const double x=viewport_.x+position*scale_x;
                const double top=std::max(0.,viewport_.y+region.origin.y*scale);
                const double bottom=std::min(viewport_.height,viewport_.y+(double(region.origin.y)+region.extent.height)*scale);
                if (x>=0 && x<viewport_.width && bottom>top)
                    drawing.panels.push_back({{float(x),float(top),Metric::stroke1,float(bottom-top)},color,color});
            } else {
                if (position<region.origin.y || position>double(region.origin.y)+region.extent.height) return;
                const double y=viewport_.y+position*scale;
                const double left=std::max(0.,viewport_.x+region.origin.x*scale_x);
                const double right=std::min(viewport_.width,viewport_.x+(double(region.origin.x)+region.extent.width)*scale_x);
                if (y>=0 && y<viewport_.height && right>left)
                    drawing.panels.push_back({{float(left),float(y),float(right-left),Metric::stroke1},color,color});
            }
        };
        const auto preview=[&](const DocumentGuide& guide) {
            if (!guide_gesture_) return guide.position;
            const auto found=std::ranges::find(guide_gesture_->original,guide.id,&DocumentGuide::id);
            if (found==guide_gesture_->original.end()) return guide.position;
            return found->position+(guide.orientation==GuideOrientation::Vertical ?
                guide_gesture_->current.x-guide_gesture_->down.x : guide_gesture_->current.y-guide_gesture_->down.y);
        };
        for (const auto& guide:doc.relations.guides)
            draw_guide(guide,preview(guide),std::ranges::find(selected_guides_,guide.id)!=selected_guides_.end());
        if (guide_gesture_ && guide_gesture_->creating && !guide_gesture_->original.empty())
            draw_guide(guide_gesture_->original.front(),preview(guide_gesture_->original.front()),true);
    }
#endif
    const auto publish_started = profiling ? ProfileClock::now() : ProfileClock::time_point{};
    if (profiling) stroke_profile_.render_ready(profile_timestamp(publish_started));
    present_drawing(std::move(drawing), viewport_.visible_tiles);
    if (profiling) {
        profile_sample.widget_publish_us = profile_elapsed(publish_started);
        profile_sample.total_us = profile_elapsed(profile_start);
        stroke_profile_.render(profile_sample);
    }
    // Never evict a tile still visible in the submitted scene, even if a very
    // large viewport exceeds the ordinary offscreen cache capacity.
    if (pattern_preview_) {
        const auto target=std::max<std::size_t>(96,pattern_visible.size());
        for (auto it=cache_.begin();it!=cache_.end() && cache_.size()>target;)
            if (pattern_visible.contains(it->first)) ++it; else it=cache_.erase(it);
    } else trim_canvas_tile_cache(cache_, {lod, left, top, right, bottom, frame_, viewport_.visible_tiles}, 96);
}
bool CanvasView::update_crop(Point point)
{
    if (!crop_ || crop_drag_==CropDrag::None || !std::isfinite(point.x) || !std::isfinite(point.y)) return false;
    const auto extent=artwork_->document().extent;
    point.x=std::clamp(point.x,0.,double(extent.width));point.y=std::clamp(point.y,0.,double(extent.height));
    if (crop_drag_==CropDrag::Move && crop_saved_) {
        const auto& old=*crop_saved_;
        auto dx=std::clamp(point.x-crop_drag_start_.x,-old.left,double(extent.width)-old.right);
        auto dy=std::clamp(point.y-crop_drag_start_.y,-old.top,double(extent.height)-old.bottom);
        const std::array x{old.left+dx, old.right+dx}, y{old.top+dy, old.bottom+dy};
        const auto correction = snapped_translation(x, y);
        if (!correction) { report_error(std::string(correction.error())); return false; }
        dx=std::clamp(dx+correction->x,-old.left,double(extent.width)-old.right);
        dy=std::clamp(dy+correction->y,-old.top,double(extent.height)-old.bottom);
        *crop_={old.left+dx,old.top+dy,old.right+dx,old.bottom+dy};return true;
    }
    const auto snapped = snapped_point(point);
    if (!snapped) { report_error(std::string(snapped.error())); return false; }
    point.x=std::clamp(snapped->x,0.,double(extent.width));
    point.y=std::clamp(snapped->y,0.,double(extent.height));
    double dx=point.x-crop_anchor_.x,dy=point.y-crop_anchor_.y;
    if (std::isfinite(crop_aspect) && crop_aspect>0 && (std::abs(dx)>0 || std::abs(dy)>0)) {
        const double sx=dx<0?-1:1,sy=dy<0?-1:1;
        const double maxWidth=sx<0?crop_anchor_.x:extent.width-crop_anchor_.x;
        const double maxHeight=sy<0?crop_anchor_.y:extent.height-crop_anchor_.y;
        const double width=std::min({std::max(std::abs(dx),std::abs(dy)*crop_aspect),maxWidth,maxHeight*crop_aspect});
        dx=sx*width;dy=sy*width/crop_aspect;
    }
    *crop_={std::min(crop_anchor_.x,crop_anchor_.x+dx),std::min(crop_anchor_.y,crop_anchor_.y+dy),
            std::max(crop_anchor_.x,crop_anchor_.x+dx),std::max(crop_anchor_.y,crop_anchor_.y+dy)};
    return true;
}
void CanvasView::update_perspective(Point point)
{
    if (!perspective_ || perspective_drag_ == -3 || !std::isfinite(point.x) || !std::isfinite(point.y)) return;
    const auto extent=artwork_->document().extent;
    point.x=std::clamp(point.x,0.,double(extent.width));point.y=std::clamp(point.y,0.,double(extent.height));
    if (perspective_drag_ == -2) {
        const double left=std::min(crop_anchor_.x,point.x),top=std::min(crop_anchor_.y,point.y);
        const double right=std::max(crop_anchor_.x,point.x),bottom=std::max(crop_anchor_.y,point.y);
        *perspective_={Point{left,top},Point{right,top},Point{right,bottom},Point{left,bottom}};
    } else if (perspective_drag_ == -1 && perspective_saved_) {
        double left=extent.width,right=0,top=extent.height,bottom=0;
        for(const auto& p:*perspective_saved_){left=std::min(left,p.x);right=std::max(right,p.x);top=std::min(top,p.y);bottom=std::max(bottom,p.y);}
        const auto dx=std::clamp(point.x-crop_drag_start_.x,-left,double(extent.width)-right);
        const auto dy=std::clamp(point.y-crop_drag_start_.y,-top,double(extent.height)-bottom);
        for(std::size_t i=0;i<4;++i)(*perspective_)[i]={(*perspective_saved_)[i].x+dx,(*perspective_saved_)[i].y+dy};
    } else if (perspective_drag_>=0 && perspective_drag_<4) (*perspective_)[std::size_t(perspective_drag_)]=point;
}
bool CanvasView::apply_crop()
{
    if (perspective_ && tool == "perspective-crop") {
        if (perspective_drag_!=-3) {if(status)status("Finish the current crop gesture");return false;}
        if (artwork_->revision()!=crop_revision_) {cancel();report_error("The document changed; crop was canceled");return false;}
        const auto& p=*perspective_;
        const auto length=[](Point a,Point b){return std::hypot(a.x-b.x,a.y-b.y);};
        double w=(length(p[0],p[1])+length(p[3],p[2]))/2;
        double h=(length(p[0],p[3])+length(p[1],p[2]))/2;
        if (std::isfinite(crop_aspect) && crop_aspect>0 && w>0 && h>0) { const auto area=w*h;w=std::sqrt(area*crop_aspect);h=w/crop_aspect; }
        if (!std::isfinite(w) || !std::isfinite(h) || w<1 || h<1 || w>32768 || h>32768) {if(status)status("Perspective crop must have a positive bounded size");return false;}
        if (!artwork_->perspective_crop(p,{int(std::lround(w)),int(std::lround(h))})) {report_error(artwork_->error());return false;}
        perspective_.reset();perspective_saved_.reset();perspective_drag_=-3;fit();if(status)status("Perspective crop applied; layers rasterized");return true;
    }
    if (!crop_) {if(status)status("Draw a crop rectangle first");return false;}
    if (crop_drag_!=CropDrag::None) {if(status)status("Finish the current crop gesture");return false;}
    if (artwork_->revision()!=crop_revision_) {cancel();report_error("The document changed; crop was canceled");return false;}
    const auto& extent=artwork_->document().extent;
    const int left=std::clamp(int(std::floor(crop_->left)),0,extent.width),top=std::clamp(int(std::floor(crop_->top)),0,extent.height);
    const int right=std::clamp(int(std::ceil(crop_->right)),0,extent.width),bottom=std::clamp(int(std::ceil(crop_->bottom)),0,extent.height);
    if(right<=left || bottom<=top) {if(status)status("Crop rectangle must have a positive size");return false;}
    bool applied = false;
    if (crop_destructive) {
        const std::array<Point,4> corners{{{double(left),double(top)},{double(right),double(top)},
            {double(right),double(bottom)},{double(left),double(bottom)}}};
        applied = artwork_->perspective_crop(corners,{right-left,bottom-top},true);
    } else applied = artwork_->reframe_canvas({{left,top},{right-left,bottom-top}});
    if (!applied) {report_error(artwork_->error());return false;}
    crop_.reset();crop_saved_.reset();crop_drag_=CropDrag::None;fit();
    if(status)status(crop_destructive ? "Canvas cropped; layers rasterized and original sources removed" : "Canvas cropped non-destructively");return true;
}
void CanvasView::cancel()
{
    cancel_brush_pointer();
    stroke_profile_.cancel();
    active_mixer_stroke_ = false;
    const bool paint = artwork_->stroke_active() && !quick_mask_ && !clone_mask_;
    crop_.reset();crop_saved_.reset();crop_drag_=CropDrag::None;
    snap_preview_.reset();
    snap_layer_snapshot_.reset();
    smart_guide_snapshot_.reset();
#if CONGREGATION_LAYER_SLICE_API
    guide_gesture_.reset();
#endif
    perspective_.reset();perspective_saved_.reset();perspective_drag_=-3;
    artwork_->cancel();
    drag_ = panning_ = zooming_ = selecting_ = space_ = false;
    lasso_path_.clear();
    polygon_path_.clear();
    magnetic_preview_.clear(); magnetic_anchors_.clear(); magnetic_reference_.reset(); magnetic_tiled_=false;
    polygon_active_ = false;
    if (quick_mask_) { quick_mask_->cancel_stroke(); quick_mask_.reset(); quick_mask_dense_before_.reset(); quick_mask_tiled_before_.reset(); if (quick_mask_changed) quick_mask_changed(false); }
    clone_mask_.reset();clone_reference_.reset();clone_selection_.reset();clone_tiled_selection_.reset();
#if CONGREGATION_LAYER_SLICE_API
    scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
#endif
    if (paint) schedule_stroke_render();
    else render();
}
bool CanvasView::begin_quick_mask()
{
    if (pattern_preview_) {if(status)status("Turn off Pattern Preview before using Quick Mask");return false;}
    if (quick_mask_) return true;
    if (artwork_->stroke_active() || drag_ || polygon_active_) cancel();
    const auto& doc=artwork_->document();const auto origin=canvasOrigin(doc);
    const bool tiled=doc.canvasMode==CanvasMode::Infinite || std::uint64_t(doc.extent.width)*doc.extent.height>64ULL*1024*1024;
    std::string error;
    if(tiled) {
        auto current=artwork_->tiled_selection_handle();TiledMask initial;
        if(current)initial=*current;
        else {
            auto full=TiledMask::rectangle({origin,doc.extent},{double(origin.x),double(origin.y)},
                {double(origin.x)+doc.extent.width,double(origin.y)+doc.extent.height},false);
            if(!full){report_error(full.error);return false;}initial=std::move(*full);
        }
        quick_mask_=QuickMask::create_tiled(std::move(initial),error);
    } else quick_mask_=QuickMask::create(doc.extent,artwork_->selection_mask(),error);
    if (!quick_mask_) { report_error(error); return false; }
    quick_mask_revision_=artwork_->revision();quick_mask_dense_before_=artwork_->selection_mask_handle();quick_mask_tiled_before_=artwork_->tiled_selection_handle();
    if (quick_mask_changed) quick_mask_changed(true);
    render(); return true;
}
bool CanvasView::commit_quick_mask()
{
    if (!quick_mask_) return false;
    if (quick_mask_->stroke_active()) { if (status) status("Finish the current mask stroke before applying"); return false; }
    if(artwork_->revision()!=quick_mask_revision_ || artwork_->selection_mask_handle()!=quick_mask_dense_before_ || artwork_->tiled_selection_handle()!=quick_mask_tiled_before_) {
        report_error("The document or selection changed; cancel quick mask and try again");return false;
    }
    if (quick_mask_->changed()) {
        if(quick_mask_->tiled()) {
            const auto* mask=quick_mask_->tiled_mask();
            if(!mask) {report_error("Cannot read the quick mask");return false;}
            if(!artwork_->apply_tiled_selection_mask(*mask)) {report_error(artwork_->error());return false;}
        } else {
            auto mask=quick_mask_->mask();
            if (!mask) { report_error("Insufficient memory for quick mask"); return false; }
            if (!artwork_->apply_selection_mask(std::move(*mask))) { report_error(artwork_->error()); return false; }
        }
    }
    quick_mask_.reset();quick_mask_dense_before_.reset();quick_mask_tiled_before_.reset();if (quick_mask_changed) quick_mask_changed(false);
    render();return true;
}
bool CanvasView::quick_mask_undo()
{
    if (!quick_mask_ || !quick_mask_->undo()) return false;
    render();return true;
}
bool CanvasView::quick_mask_redo()
{
    if (!quick_mask_ || !quick_mask_->redo()) return false;
    render();return true;
}
bool CanvasView::quick_mask_toggle_last_state()
{
    if (!quick_mask_ || !quick_mask_->toggle_last_state()) return false;
    render();return true;
}
std::optional<std::vector<Point>> CanvasView::magnetic_segment(Point point, bool manual)
{
    if ((!magnetic_reference_ && !magnetic_tiled_) || polygon_path_.empty()) return std::nullopt;
    if (artwork_->revision()!=magnetic_revision_) {
        cancel();report_error("The reference changed; magnetic selection was canceled");return std::nullopt;
    }
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) {if(status)status("Invalid magnetic selection point");return std::nullopt;}
    const auto& doc=artwork_->document();const auto origin=canvasOrigin(doc);
    const auto clampWorld=[&](Point p) {return Point{std::clamp(p.x,double(origin.x),double(origin.x)+doc.extent.width-1),
                                                      std::clamp(p.y,double(origin.y),double(origin.y)+doc.extent.height-1)};};
    const auto from=clampWorld(polygon_path_.back()),to=clampWorld(point);
    if (manual) return std::vector<Point>{from,to};
    MagneticPathOptions options;options.radius=std::clamp(magnetic_radius/viewport_.scale,1.,64.);options.maxSearchPixels=131072;
    std::optional<RasterLayer> bounded;const RasterLayer* reference=magnetic_reference_ ? &*magnetic_reference_ : nullptr;
    auto refOrigin=origin;
    if (magnetic_tiled_) {
        const auto pad=std::ceil(options.radius)+2.;
        const double left=std::max(double(origin.x),std::floor(std::min(from.x,to.x))-pad);
        const double top=std::max(double(origin.y),std::floor(std::min(from.y,to.y))-pad);
        const double right=std::min(double(origin.x)+doc.extent.width,std::floor(std::max(from.x,to.x))+pad+1);
        const double bottom=std::min(double(origin.y)+doc.extent.height,std::floor(std::max(from.y,to.y))+pad+1);
        if(right<=left || bottom<=top || (right-left)*(bottom-top)>1048576.) {
            report_error("Magnetic reference exceeds the working budget");return std::nullopt;
        }
        const CanvasRegion region{{int(left),int(top)},{int(right-left),int(bottom-top)}};
        auto rendered=renderFrameRegion(doc,static_cast<FrameIndex>(frame_),region,region.extent);
        if(!rendered.ok()){report_error(rendered.message);return std::nullopt;}
        bounded=std::move(rendered.pixels);reference=&*bounded;refOrigin=region.origin;
    }
    if (!reference) return std::nullopt;
    auto traced=magneticSelectionPath(*reference,{from.x-refOrigin.x,from.y-refOrigin.y},
                                       {to.x-refOrigin.x,to.y-refOrigin.y},options);
    if(!traced.ok()){report_error(traced.error);return std::nullopt;}
    for(auto& value:traced.points){value.x+=refOrigin.x;value.y+=refOrigin.y;}
    return std::move(traced.points);
}

void CanvasView::finish_polygon(bool manual)
{
    if (tool == "magnetic-lasso" && magnetic_anchors_.size() < 3) {
        if (status) status("The magnetic lasso needs at least three anchors"); return;
    }
    if (tool == "magnetic-lasso" && artwork_->revision() != magnetic_revision_) {
        cancel(); report_error("The reference changed; magnetic selection was canceled"); return;
    }
    if (tool == "magnetic-lasso") {
        try {
            auto closing=magnetic_segment(polygon_path_.front(),manual);
            if(!closing || closing->empty()) return;
            if(closing->size()-1>4096-polygon_path_.size()) {if(status)status("Magnetic selection path has too many points");return;}
            polygon_path_.insert(polygon_path_.end(),closing->begin()+1,closing->end());
        } catch(const std::bad_alloc&) {cancel();report_error("Insufficient memory for magnetic selection");return;}
    }
    if (polygon_path_.size() < 3) {
        if (status) status("The polygon lasso needs at least three points");
        return;
    }
    auto path = std::move(polygon_path_);
    magnetic_preview_.clear(); magnetic_anchors_.clear(); magnetic_reference_.reset(); magnetic_tiled_=false;
    polygon_active_ = false;
    if (!artwork_->set_polygon_selection(path, polygon_operation_, {selection_antialias, selection_feather}))
        report_error(artwork_->error());
    render();
}
bool CanvasView::hit(Point point)
{
    const auto& document = artwork_->document();
    for (std::size_t i = document.layers.size(); i > 0; --i)
    {
        const auto& layer = document.layers[i - 1];
        if (!layerProperties(layer).visible)
            continue;
        auto rendered = renderFrameLayerTiles(
            document, frame_, i - 1,
            {{{{int(std::floor(point.x)), int(std::floor(point.y))}, {1, 1}}, {1, 1}}});
        if (rendered.ok() && !rendered.tiles.empty() && !rendered.tiles[0].pixels.pixels.empty() &&
            (rendered.tiles[0].pixels.pixels[0] >> 24) > 8) {
            // Linked layers participate in movement even when only one row is
            // selected. The artwork transaction checks every target's locks.
            const auto selected = artwork_->linked_transform_layers();
            const auto& id = layerProperties(layer).id;
            if (selected.size() > 1 && std::ranges::find(selected, id) != selected.end()) return true;
            return artwork_->select(id);
        }
    }
    return false;
}

StrokePoint CanvasView::stroke_sample(const ii::gui::WidgetInput& event, Point point, bool first)
{
    const bool has_time = std::isfinite(event.timestamp) && event.timestamp > 0;
    if (first) { stroke_clock_ = stroke_native_elapsed_ = 0; stroke_last_timestamp_ = has_time ? event.timestamp : 0; }
    else {
        const double delta = has_time && stroke_last_timestamp_ > 0 && event.timestamp >= stroke_last_timestamp_
            ? event.timestamp - stroke_last_timestamp_ : 1.0 / 120.0;
        stroke_native_elapsed_ += delta;
        stroke_clock_ = std::max(stroke_clock_, stroke_native_elapsed_);
        stroke_last_timestamp_ = has_time ? event.timestamp : 0;
    }
    StrokePoint sample;
    sample.position = snap_brush_to_pixels
        ? DocumentPoint{std::floor(point.x) + .5, std::floor(point.y) + .5}
        : DocumentPoint{point.x, point.y};
    sample.pressure = event.device == ii::gui::PointerDevice::mouse ? 1 : event.pressure;
    sample.time = stroke_clock_;
    sample.tiltX = (view_flipped_ ? -event.tilt_x : event.tilt_x) / 90.0;
    sample.tiltY = event.tilt_y / 90.0;
    sample.rotationRadians = event.rotation * std::numbers::pi / 180.0;
    if (view_flipped_ && event.device != ii::gui::PointerDevice::mouse)
        sample.rotationRadians = std::numbers::pi - sample.rotationRadians;
    last_stroke_sample_ = sample;
    return sample;
}
bool CanvasView::airbrush_active() const
{
    return airbrush_stroke_ && tool == "brush" && drag_ && (quick_mask_ ? quick_mask_->stroke_active() :
#if CONGREGATION_LAYER_SLICE_API
        scene_3d_stroke_ ? scene_3d_stroke_->editor.strokeActive() :
#endif
        artwork_->stroke_active());
}
void CanvasView::cancel_airbrush_stroke()
{
    active_mixer_stroke_ = false;
    const bool paint = !quick_mask_ && artwork_->stroke_active();
    if (quick_mask_ && quick_mask_->stroke_active()) quick_mask_->cancel_stroke();
#if CONGREGATION_LAYER_SLICE_API
    else if(scene_3d_stroke_) {scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();}
#endif
    else if (paint) artwork_->cancel();
    airbrush_stroke_ = false;
    drag_ = panning_ = zooming_ = selecting_ = false;
    if (paint) schedule_stroke_render();
    else render();
}
bool CanvasView::airbrush_tick(double elapsed)
{
    if (!airbrush_active() || !std::isfinite(elapsed) || elapsed < 0) return false;
    if (elapsed <= stroke_clock_) return true;
    auto sample = last_stroke_sample_;
    sample.time = elapsed;
    bool ok;
    if (quick_mask_) {
        const auto origin = canvasOrigin(artwork_->document());
        if(!quick_mask_->tiled()) {sample.position.x -= origin.x; sample.position.y -= origin.y;}
        ok = quick_mask_->extend(sample);
        if (!ok)
            report_error(quick_mask_->error());
    }
#if CONGREGATION_LAYER_SLICE_API
    else if(scene_3d_stroke_) {
        if(!scene_3d_stroke_current()) {cancel();report_error("The 3D layer or selection changed during the stroke");return false;}
        auto result=advance_scene_3d_stroke(*scene_3d_stroke_,sample,false);ok=bool(result);
        if(!result) {const auto message=result.error();cancel();report_error(message);}
        else if(scene_3d_preview_changed)scene_3d_preview_changed();
    }
#endif
    else {
        ok = artwork_->extend_input(sample);
        if (!ok)
            report_error(artwork_->error());
        schedule_stroke_render();
    }
    if (!ok) { airbrush_stroke_ = false; return false; }
    stroke_clock_ = elapsed;
    if (quick_mask_) render();
    return true;
}
#if CONGREGATION_LAYER_SLICE_API
bool CanvasView::scene_3d_stroke_current() const {
    if(!scene_3d_stroke_ || artwork_->recovery()!=scene_3d_stroke_document_ ||
       artwork_->revision()!=scene_3d_stroke_revision_ || artwork_->history_generation()!=scene_3d_stroke_generation_ ||
       artwork_->selected()!=scene_3d_stroke_->layer || artwork_->selected_layers().size()!=1 ||
       artwork_->layer_mask_selected() || frame_!=int(scene_3d_stroke_->frame) ||
       artwork_->selection_mask_handle()!=scene_3d_stroke_->selection ||
       artwork_->tiled_selection_handle()!=scene_3d_stroke_->tiled_selection)return false;
    const auto* item=findLayer(artwork_->document(),scene_3d_stroke_->layer);
    const auto* source=item ? staticLayerSource(*item) : nullptr;
    const auto* raster=source ? findRasterAsset(artwork_->document(),source->assetId) : nullptr;
    return source && source->assetId==scene_3d_stroke_->asset && raster && raster->scene3D==scene_3d_stroke_->archive;
}
void CanvasView::clear_scene_3d_live_preview() {
    if(scene_3d_live_preview_) {scene_3d_live_preview_.reset();cache_.clear();}
}
std::expected<Scene3DStrokePreview,std::string> CanvasView::scene_3d_preview_snapshot() const {
    if(!scene_3d_stroke_current())return std::unexpected("The 3D stroke is no longer active");
    auto pixels=snapshot_scene_3d_stroke(*scene_3d_stroke_);if(!pixels)return std::unexpected(pixels.error());
    return Scene3DStrokePreview{scene_3d_stroke_document_,scene_3d_stroke_revision_,scene_3d_stroke_generation_,
        scene_3d_stroke_epoch_,scene_3d_stroke_->layer,scene_3d_stroke_->asset,scene_3d_stroke_->frame,
        scene_3d_stroke_->erase,scene_3d_stroke_->archive,scene_3d_stroke_->selection,
        scene_3d_stroke_->tiled_selection,std::move(*pixels)};
}
bool CanvasView::publish_scene_3d_preview(std::uint64_t epoch,::RasterLayer image) {
    if(epoch!=scene_3d_stroke_epoch_ || !scene_3d_stroke_current() || image.width<=0 || image.height<=0 ||
       std::uint64_t(image.width)*image.height!=image.pixels.size() ||
       image.pixels.size()>scene_3d_stroke_maximum_pixels)return false;
    try {
        constexpr int side=BitmapPreviewTileSide;
        const auto columns=(std::size_t(image.width)+side-1)/side,rows=(std::size_t(image.height)+side-1)/side;
        if(columns && rows>std::numeric_limits<std::size_t>::max()/columns)return false;
        SelectionPreview preview;preview.asset_id=scene_3d_stroke_->asset;preview.layer_id=scene_3d_stroke_->layer;
        preview.pixels.reserve(columns*rows);std::vector<DevicePixelRect> bounds;bounds.reserve(columns*rows);
        for(int y=0;y<image.height;y+=side)for(int x=0;x<image.width;x+=side) {
            std::vector<std::uint32_t> tile(std::size_t(side)*side,0);
            const auto width=std::min(side,image.width-x),height=std::min(side,image.height-y);
            for(int row=0;row<height;++row)
                std::copy_n(image.pixels.begin()+std::size_t(y+row)*image.width+x,width,tile.begin()+std::size_t(row)*side);
            preview.pixels.push_back(std::move(tile));bounds.push_back({{x,y},side,side});
        }
        preview.tiles.reserve(bounds.size());
        for(std::size_t i=0;i<bounds.size();++i)preview.tiles.push_back({bounds[i],preview.pixels[i]});
        scene_3d_live_preview_=std::move(preview);cache_.clear();render();return true;
    } catch(const std::bad_alloc&) {return false;}
}
#endif
// Both eyedropper paths read the displayed composite in document coordinates,
// including the current frame's layer transforms and visibility.
void CanvasView::sample_canvas_color(Point point)
{
    if (pattern_preview_) {
        const auto& extent=artwork_->document().extent;
        const auto x=periodic_coordinate(point.x,extent.width),y=periodic_coordinate(point.y,extent.height);
        if (!x || !y) {if(status)status("Invalid pattern coordinate");return;}
        point={*x,*y};
    }
    constexpr double lower = std::numeric_limits<int>::min();
    constexpr double upper = std::numeric_limits<int>::max();
    if (point.x >= lower && point.x < upper && point.y >= lower && point.y < upper)
    {
        const auto pixel = renderFrameRegion(
            artwork_->document(), frame_,
            {{int(std::floor(point.x)), int(std::floor(point.y))}, {1, 1}}, {1, 1});
        if (pixel.ok() && !pixel.pixels.pixels.empty())
        {
            if (brush_pointer_)
                brush_pointer_->comparison = BrushPointerGesture::Comparison{pixel.pixels.pixels.front(), color};
            color = pixel.pixels.pixels.front();
            if (tool == "eyedropper")
                tool = "brush";
            if (color_picked)
                color_picked(color);
            return;
        }
    }
    if (status)
        status("Choose a point inside the canvas");
}

// A modified press owns its move and release events even if the modifier
// keys are released first. Brush edits go back to the active profile's model.
bool CanvasView::brush_pointer_shortcut(const ii::gui::WidgetInput& event)
{
    using K = ii::gui::WidgetInputKind;
    using Mode = BrushPointerGesture::Mode;
    if (event.kind == K::pointer_down)
    {
        if (brush_pointer_)
            return true;
        if (tool != "brush" || drag_ || artwork_->stroke_active() || space_ ||
            event.device != ii::gui::PointerDevice::mouse || event.buttons != 1 ||
            !event.alt || event.shift)
            return false;

        const bool adjust = event.meta || event.control;
        brush_pointer_ = BrushPointerGesture{adjust ? Mode::choose_axis : Mode::sample_color,
                                             {event.x, event.y}, brush_size, settings.hardness * 100,
                                             event.device, event.device_id};
        if (!adjust)
            sample_canvas_color(world(event.x, event.y));
        return true;
    }
    if (!brush_pointer_ || (event.kind != K::pointer_move && event.kind != K::pointer_up))
        return false;
    if (event.device != brush_pointer_->device || event.device_id != brush_pointer_->device_id)
        return true;
    if (brush_pointer_->mode == Mode::sample_color) {
        if (event.kind == K::pointer_up) cancel_brush_pointer();
        return true;
    }

    auto gesture = *brush_pointer_;
    const double dx = event.x - gesture.origin.x;
    const double dy = event.y - gesture.origin.y;
    const bool finite = std::isfinite(dx) && std::isfinite(dy);
    if (finite && gesture.mode == Mode::choose_axis &&
        std::max(std::abs(dx), std::abs(dy)) >= Metric::space4)
    {
        gesture.mode = std::abs(dx) >= std::abs(dy) ? Mode::size : Mode::hardness;
        brush_pointer_->mode = gesture.mode;
    }
    if (event.kind == K::pointer_up)
        cancel_brush_pointer();
    if (finite && brush_parameter_requested)
    {
        if (gesture.mode == Mode::size)
            brush_parameter_requested(ToolParameter::size, gesture.size + std::round(dx));
        else if (gesture.mode == Mode::hardness)
            brush_parameter_requested(ToolParameter::hardness, gesture.hardness_percent + std::round(dy));
    }
    return true;
}

ii::core::Result<bool> CanvasView::input(const ii::gui::WidgetInput& event)
{
    using K = ii::gui::WidgetInputKind;
    using Key = ii::gui::WidgetKey;
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_navigation_only_ && event.kind==K::pointer_down) {
        if (!sequence_pixels_) {if (status) status("The sequence frame is loading");return true;}
        if (!space_ && tool!="pan" && tool!="zoom" && !(event.buttons&4)) {
            if (status) status("Switch to the canvas timeline to edit artwork");
            return true;
        }
    }
#endif
    const bool moved = event.kind == K::pointer_move || event.kind == K::pointer_down || event.kind == K::pointer_up;
    const bool left = event.kind == K::pointer_leave || event.kind == K::pointer_cancel || event.kind == K::focus_lost;
    if (moved || left) {
        const bool inside = event.x >= 0 && event.y >= 0 && event.x < viewport_.width && event.y < viewport_.height;
        if (!left && inside && event.device == ii::gui::PointerDevice::mouse)
            mouse_position_ = ii::gui::WidgetPoint{event.x, event.y};
        else
            mouse_position_.reset();
        if ((left || !inside) && brush_pointer_) brush_pointer_->comparison.reset();
    }
    auto result = handle_input(event);
    if (!result) report_error(result.error().message);
#if CONGREGATION_LAYER_SLICE_API
    // Notes are view-only markers; hovering reports their owned text through
    // the existing status surface without opening an editing interface.
    if (moved || left) {
        const DocumentNote *hovered=nullptr;
        if (!left && mouse_position_ && document_notes_visible && extras && !quick_mask_ &&
            !interaction_active() && !presentation && artwork_ && !artwork_->recovery().empty()) {
            const auto point=world(event.x,event.y);
            const double sx=horizontal_scale(),sy=viewport_.scale;
            if (std::isfinite(sx) && std::isfinite(sy) && sx>0 && sy>0) {
                const auto &notes=artwork_->document().notes;
                for (auto it=notes.rbegin();it!=notes.rend();++it)
                    if (point.x>=it->x && point.y>=it->y &&
                        point.x<it->x+Metric::size18/sx && point.y<it->y+Metric::size18/sy) {
                        hovered=&*it;break;
                    }
            }
        }
        const auto revision=artwork_ ? artwork_->revision() : 0;
        if (hovered && (!hovered_note_id_ || *hovered_note_id_!=hovered->id || hovered_note_revision_!=revision)) {
            hovered_note_id_=hovered->id;hovered_note_revision_=revision;
            if (status) status(hovered->author.empty() ? hovered->text : hovered->author+": "+hovered->text);
        } else if (!hovered && hovered_note_id_) {
            hovered_note_id_.reset();hovered_note_revision_=0;
            if (status) status("");
        }
    }
#endif
    if (moved || left || ((event.kind == K::key_down || event.kind == K::key_up) &&
                         (event.key == Key::space || event.key == Key::escape)))
        refresh_pointer();
    return result;
}

#if CONGREGATION_LAYER_SLICE_API
void CanvasView::clear_guide_selection()
{
    if (selected_guides_.empty()) return;
    selected_guides_.clear();
    if (guide_selection_changed) guide_selection_changed();
}

// Guide input owns a detached, revision-checked preview until pointer release.
// It never mutates the document; the window explicitly authorizes and applies
// one undoable edit through guide_edit_requested on the owner thread.
std::optional<bool> CanvasView::handle_guide_input(const ii::gui::WidgetInput& event)
{
    using K=ii::gui::WidgetInputKind;
    using Key=ii::gui::WidgetKey;
    if (guide_gesture_) {
        if (event.kind==K::focus_lost || event.kind==K::pointer_cancel ||
            (event.kind==K::key_down && event.key==Key::escape)) {
            guide_gesture_.reset();render();
            return event.kind==K::key_down;
        }
        if (event.kind!=K::pointer_move && event.kind!=K::pointer_up) return std::nullopt;
        if (event.device!=guide_gesture_->device || event.device_id!=guide_gesture_->device_id) return true;
        const auto point=world(event.x,event.y);
        if (!std::isfinite(point.x) || !std::isfinite(point.y)) return true;
        auto& gesture=*guide_gesture_;
        gesture.current=point;
        const auto& doc=artwork_->document();
        if (event.shift && !gesture.original.empty()) {
            const auto& anchor=gesture.original.front();
            auto region=documentViewRegion(doc);
            if (!anchor.artboardId.empty()) {
                const auto* board=findArtboard(doc,anchor.artboardId);
                if (!board) {guide_gesture_.reset();render();return true;}
                region=board->region;
            }
            const auto ruler=canvas_ruler_geometry(viewport_.x,viewport_.y,horizontal_scale(),viewport_.scale,
                region.origin.x,region.origin.y,region.extent.width,region.extent.height);
            if (anchor.orientation==GuideOrientation::Vertical) {
                const auto value=anchor.position+gesture.current.x-gesture.down.x;
                gesture.current.x+=std::round(value/ruler.step)*ruler.step-value;
            } else {
                const auto value=anchor.position+gesture.current.y-gesture.down.y;
                gesture.current.y+=std::round(value/ruler.step_y)*ruler.step_y-value;
            }
        }
        if (event.kind==K::pointer_move) {render();return true;}

        // Take ownership before invoking the window: its callback may cause a
        // synchronous history notification and can re-enter view rendering.
        auto completed=std::move(*guide_gesture_);guide_gesture_.reset();
        if (artwork_->revision()!=completed.revision) {
            report_error("The document changed; guide movement was canceled");render();return true;
        }
        auto region=documentViewRegion(doc);
        if (!completed.original.front().artboardId.empty()) {
            const auto* board=findArtboard(doc,completed.original.front().artboardId);
            if (!board) {render();return true;}
            region=board->region;
        }
        const bool inside=point.x>=region.origin.x && point.y>=region.origin.y &&
            point.x<=double(region.origin.x)+region.extent.width &&
            point.y<=double(region.origin.y)+region.extent.height;
        try {
            GuideRequest request;request.maximum_guides=SerializationLimits{}.maximumGuides;
            std::vector<DocumentGuide> additions;
            std::vector<GuideMove> moves;
            std::vector<std::string> removals;
            if (completed.creating) {
                if (!inside) {render();return true;}
                additions=completed.original;
                auto& guide=additions.front();
                guide.position+=guide.orientation==GuideOrientation::Vertical ?
                    completed.current.x-completed.down.x : completed.current.y-completed.down.y;
                request.operation=GuideOperation::add;request.additions=additions;
            } else {
                for (const auto& guide:completed.original) {
                    const auto delta=guide.orientation==GuideOrientation::Vertical ?
                        completed.current.x-completed.down.x : completed.current.y-completed.down.y;
                    if (delta==0) continue;
                    auto scope=documentViewRegion(doc);
                    if (!guide.artboardId.empty()) {
                        const auto* board=findArtboard(doc,guide.artboardId);
                        if (!board) {render();return true;}
                        scope=board->region;
                    }
                    const bool vertical=guide.orientation==GuideOrientation::Vertical;
                    const auto start=double(vertical ? scope.origin.x : scope.origin.y);
                    const auto extent=double(vertical ? scope.extent.width : scope.extent.height);
                    const auto position=guide.position+delta;
                    const auto worldPosition=position+(guide.artboardId.empty() ? 0. : start);
                    if (worldPosition<start || worldPosition>start+extent) removals.push_back(guide.id);
                    else moves.push_back({guide.id,position});
                }
                if (moves.empty() && removals.empty()) {render();return true;}
                request.operation=moves.empty() ? GuideOperation::remove : removals.empty() ? GuideOperation::move : GuideOperation::move_and_remove;
                request.moves=moves;request.ids=removals;
            }
            const bool applied=guide_edit_requested && guide_edit_requested(request,completed.revision);
            if (applied && completed.creating) {
                selected_guides_={additions.front().id};
                if (guide_selection_changed) guide_selection_changed();
            } else if (applied && !removals.empty()) {
                std::erase_if(selected_guides_,[&](const auto& id){return std::ranges::find(removals,id)!=removals.end();});
                if (guide_selection_changed) guide_selection_changed();
            }
        } catch (const std::bad_alloc&) {report_error("Insufficient memory to edit guides");}
        render();return true;
    }
    if (event.kind!=K::pointer_down || (event.buttons && !(event.buttons&1)) || space_ ||
        presentation || pattern_preview_ || sequence_navigation_only_ || !guide_edit_requested || drag_ || brush_pointer_ ||
        polygon_active_ || crop_active() || quick_mask_ || artwork_->stroke_active() ||
        !guides_visible || guides_locked || !extras || artwork_->recovery().empty()) return std::nullopt;
    const auto& doc=artwork_->document();
    const auto point=world(event.x,event.y);
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return std::nullopt;
    const auto local_x=view_flipped_ ? viewport_.width-event.x : event.x;
    const auto region=artwork_->active_canvas_region();
    const auto ruler=canvas_ruler_geometry(viewport_.x,viewport_.y,horizontal_scale(),viewport_.scale,
        region.origin.x,region.origin.y,region.extent.width,region.extent.height);
    const bool top=rulers && doc.canvasMode==CanvasMode::Finite && local_x>=ruler.left &&
        local_x<=ruler.left+ruler.width && event.y>=ruler.top-Metric::size18 && event.y<ruler.top;
    const bool left=rulers && doc.canvasMode==CanvasMode::Finite && event.y>=ruler.top &&
        event.y<=ruler.top+ruler.height && local_x>=ruler.left-Metric::size28 && local_x<ruler.left;
    try {
        if (top || left) {
            std::set<std::string> ids;
            for (const auto& guide:doc.relations.guides) ids.insert(guide.id);
            std::string id;
            for (std::size_t n=1;n<=SerializationLimits{}.maximumGuides+1;++n) {
                id="guide-"+std::to_string(n);
                if (!ids.contains(id)) break;
            }
            if (ids.contains(id)) {report_error("Guide identities are exhausted");return true;}
            const auto* layer=findLayer(doc,artwork_->selected());
            const auto board=layer ? layerProperties(*layer).artboardId.value_or(std::string{}) : std::string{};
            if (board.empty() ? !canvas_guides_visible : !artboard_guides_visible) return std::nullopt;
            const auto orientation=left ? GuideOrientation::Vertical : GuideOrientation::Horizontal;
            const auto origin=board.empty() ? 0. : double(left ? region.origin.x : region.origin.y);
            DocumentGuide guide{std::move(id),orientation,(left ? point.x : point.y)-origin,board};
            guide_gesture_=GuideGesture{true,{std::move(guide)},point,point,artwork_->revision(),event.device,event.device_id};
            render();return true;
        }
        if (tool!="select") return std::nullopt;
        const DocumentGuide* nearest=nullptr;
        double distance=8.;
        for (const auto& guide:doc.relations.guides) {
            if (guide.artboardId.empty() ? !canvas_guides_visible : !artboard_guides_visible) continue;
            auto bounds=documentViewRegion(doc);double position=guide.position;
            if (!guide.artboardId.empty()) {
                const auto* board=findArtboard(doc,guide.artboardId);
                if (!board || !board->visible) continue;
                bounds=board->region;
                position+=guide.orientation==GuideOrientation::Vertical ? bounds.origin.x : bounds.origin.y;
            }
            if (point.x<bounds.origin.x || point.y<bounds.origin.y ||
                point.x>double(bounds.origin.x)+bounds.extent.width || point.y>double(bounds.origin.y)+bounds.extent.height) continue;
            const auto d=guide.orientation==GuideOrientation::Vertical ?
                std::abs(point.x-position)*horizontal_scale() : std::abs(point.y-position)*viewport_.scale;
            if (d<=distance) {distance=d;nearest=&guide;}
        }
        if (!nearest) {clear_guide_selection();return std::nullopt;}
        const auto selected=std::ranges::find(selected_guides_,nearest->id);
        if (event.shift && event.alt) {
            if (selected==selected_guides_.end()) selected_guides_.push_back(nearest->id);
            else selected_guides_.erase(selected);
        } else if (selected==selected_guides_.end()) selected_guides_={nearest->id};
        if (guide_selection_changed) guide_selection_changed();
        std::vector<DocumentGuide> original;
        for (const auto& guide:doc.relations.guides)
            if ((guide.artboardId.empty() ? canvas_guides_visible : artboard_guides_visible) &&
                std::ranges::find(selected_guides_,guide.id)!=selected_guides_.end()) original.push_back(guide);
        if (!original.empty())
            guide_gesture_=GuideGesture{false,std::move(original),point,point,artwork_->revision(),event.device,event.device_id};
        render();return true;
    } catch (const std::bad_alloc&) {report_error("Insufficient memory to select guides");return true;}
}
#endif

ii::core::Result<bool> CanvasView::handle_input(const ii::gui::WidgetInput& event)
{
    using K = ii::gui::WidgetInputKind;
    using Key = ii::gui::WidgetKey;
#if CONGREGATION_LAYER_SLICE_API
    if (const auto handled=handle_guide_input(event);handled) return *handled;
#endif
    if (event.kind == K::focus_lost || event.kind == K::pointer_cancel)
    {
        if (brush_pointer_)
        {
            cancel_brush_pointer();
            space_ = false;
            return false;
        }
        // A native focus change can mean clicking a tool control or beginning
        // an iPad navigation gesture. Cancel only the in-flight mask stroke;
        // keep the session so the toolbar can apply it after focus moves.
        if (quick_mask_) {
            quick_mask_->cancel_stroke();
            drag_ = panning_ = zooming_ = selecting_ = space_ = false;
            render();
        } else if (crop_) {
            if(crop_drag_!=CropDrag::None) crop_=crop_saved_;
            crop_saved_.reset();crop_drag_=CropDrag::None;drag_=panning_=zooming_=selecting_=space_=false;render();
        } else if (perspective_) {
            if(perspective_drag_!=-3) perspective_=perspective_saved_;
            perspective_saved_.reset();perspective_drag_=-3;drag_=panning_=zooming_=selecting_=space_=false;render();
        } else cancel();
        return false;
    }
    if (event.kind == K::key_down && event.key == Key::escape)
    {
        if (brush_pointer_)
            cancel_brush_pointer();
        else
            cancel();
        return true;
    }
    if (event.kind == K::key_down && !event.text_input_active && ((crop_ && tool == "crop") || (perspective_ && tool == "perspective-crop")) && event.key == Key::enter) {
        apply_crop();return true;
    }
    if (event.kind == K::key_down && !event.text_input_active && polygon_active_ && tool == "magnetic-lasso")
    {
        if (event.key == Key::backspace || event.key == Key::delete_forward) {
            if (magnetic_anchors_.size() <= 1) { cancel(); return true; }
            magnetic_anchors_.pop_back(); polygon_path_.resize(magnetic_anchors_.back()); magnetic_preview_.clear(); render(); return true;
        }
        if (event.key == Key::enter) { finish_polygon(event.control || event.meta); return true; }
    }
    if (event.kind == K::key_down && !event.text_input_active && polygon_active_ && tool == "polygon-lasso")
    {
        if (event.key == Key::backspace || event.key == Key::delete_forward) {
            polygon_path_.pop_back();
            if (polygon_path_.empty()) polygon_active_ = false;
            render();
            return true;
        }
        if (event.key == Key::enter) { finish_polygon(); return true; }
    }
    if ((event.kind == K::key_down || event.kind == K::key_up) && event.key == Key::space &&
        !event.text_input_active)
    {
        space_ = event.kind == K::key_down;
        return true;
    }
    if (event.kind == K::scroll)
    {
        if (event.control || event.meta)
            zoom(std::exp(event.scroll_y * .002), event.x, event.y);
        else
        {
            viewport_.x += view_flipped_ ? -event.scroll_x : event.scroll_x;
            viewport_.y += event.scroll_y;
            render();
        }
        return true;
    }
    if (event.kind == K::drop && pattern_preview_) {if(status)status("Turn off Pattern Preview before importing content");return true;}
    if (event.kind == K::drop && quick_mask_) { if (status) status("Finish quick mask before importing content"); return true; }
    if (event.kind == K::drop && event.content)
    {
        auto point = world(event.x, event.y);
        std::optional<std::string> target_artboard;
        if (!artwork_->import_canvas_at(point, target_artboard)) {
            report_error(artwork_->error());
            return true;
        }
        // File managers can provide both file URLs and an image preview for
        // the same item. Prefer the file list to avoid adding it twice.
        if (event.content->files.empty() && !event.content->image.empty())
        {
            auto decoded = decodeBitmap(event.content->image);
            if (decoded.ok())
            {
                const bool imported = artwork_->import_pixels(std::move(decoded.asset.pixels), "Dropped image",
                                                             point.x, point.y, target_artboard);
                if (!imported)
                    report_error(artwork_->error());
            }
            else
                report_error(decoded.result.message);
        }
        std::string report;
        for (const auto& path : event.content->files) {
            std::string warning;
            const auto file = native_path(path);
            const bool added = artwork_->import_media(file, point.x, point.y,
                                                      static_cast<FrameIndex>(frame_), &warning, target_artboard);
            // A later import can replace Artwork's error. Own each message
            // before notifying observers or advancing to the next file.
            const std::string message = added ? std::move(warning) : artwork_->error();
            if (!message.empty()) {
                const auto detail = path_text(file.filename()) + ": " + message;
                if (!added && error) error(detail);
                if (!report.empty()) report += "; ";
                report += detail;
            }
        }
        if (!report.empty() && status) status(std::move(report));
        return true;
    }
    if (presentation && (event.kind == K::pointer_down || event.kind == K::pointer_move || event.kind == K::pointer_up))
    {
        cancel_brush_pointer();
        return true;
    }
    if (pattern_preview_ && event.kind==K::pointer_down && !space_ && !(event.buttons&4) &&
        tool!="brush" && tool!="eraser" && tool!="eyedropper" && tool!="pan" && tool!="zoom") {
        if (status) status("Turn off Pattern Preview to use this tool");
        return true;
    }
    if ((brush_pointer_ || (event.kind == K::pointer_down && event.alt)) && brush_pointer_shortcut(event))
        return true;
    if (tool == "magnetic-lasso" && !space_ && !(event.buttons & 4))
    {
        if (event.kind == K::pointer_down && (!event.buttons || (event.buttons & 1))) {
            const auto point=world(event.x,event.y);
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) return true;
            try {
                if (!polygon_active_) {
                    const auto& doc=artwork_->document();
                    magnetic_tiled_=doc.canvasMode==CanvasMode::Infinite ||
                        std::uint64_t(doc.extent.width)*doc.extent.height>64ULL*1024*1024;
                    if (!magnetic_tiled_) {
                        auto reference=renderFrame(doc,static_cast<FrameIndex>(frame_));
                        if(!reference.ok()) {report_error(reference.message);return true;}
                        magnetic_reference_=std::move(reference.pixels);
                    }
                    magnetic_revision_=artwork_->revision();
                    polygon_path_.clear();magnetic_anchors_.clear();magnetic_preview_.clear();polygon_path_.push_back(point);
                    auto initial=magnetic_segment(point,event.control || event.meta);
                    if(!initial || initial->empty()) {polygon_path_.clear();magnetic_reference_.reset(); magnetic_tiled_=false;return true;}
                    polygon_path_.front()=initial->back();magnetic_anchors_.push_back(1);polygon_active_=true;
                    polygon_operation_=event.shift && event.alt ? MaskOperation::Intersect : event.shift ? MaskOperation::Add : event.alt ? MaskOperation::Subtract : MaskOperation::Replace;
                } else if (magnetic_anchors_.size()>=3 && event.timestamp>0 && polygon_last_time_>0 &&
                           event.timestamp>=polygon_last_time_ && event.timestamp-polygon_last_time_<=.4 &&
                           std::hypot(event.x-polygon_last_x_,event.y-polygon_last_y_)<=4) {
                    finish_polygon(event.control || event.meta);return true;
                } else {
                    auto segment=magnetic_segment(point,event.control || event.meta);
                    if(!segment || segment->empty()) return true;
                    if(segment->size()-1>4096-polygon_path_.size()) {if(status)status("Magnetic selection path has too many points");return true;}
                    polygon_path_.insert(polygon_path_.end(),segment->begin()+1,segment->end());
                    magnetic_anchors_.push_back(polygon_path_.size());magnetic_preview_.clear();
                }
                polygon_last_time_=event.timestamp;polygon_last_x_=event.x;polygon_last_y_=event.y;render();
            } catch(const std::bad_alloc&) {cancel();report_error("Insufficient memory for magnetic selection");}
            return true;
        }
        if (event.kind == K::pointer_up && !drag_) return true;
        if (event.kind == K::pointer_move && polygon_active_ && !drag_) {
            try { auto segment=magnetic_segment(world(event.x,event.y),event.control || event.meta);
                  if(segment && polygon_active_) {
                      if(segment->size()-1>4096-polygon_path_.size()) {magnetic_preview_.clear();if(status)status("Magnetic selection path has too many points");}
                      else magnetic_preview_=std::move(*segment);
                  } render(); }
            catch(const std::bad_alloc&) {cancel();report_error("Insufficient memory for magnetic selection");}
            return true;
        }
    }
    if (tool == "polygon-lasso" && !space_ && !(event.buttons & 4))
    {
        if (event.kind == K::pointer_down && (!event.buttons || (event.buttons & 1))) {
            const auto point = world(event.x, event.y);
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) return true;
            if (!polygon_active_) {
                polygon_active_ = true;
                polygon_path_.clear();
                polygon_operation_ = event.shift && event.alt ? MaskOperation::Intersect : event.shift ? MaskOperation::Add : event.alt ? MaskOperation::Subtract : MaskOperation::Replace;
            } else if (polygon_path_.size() >= 3 && event.timestamp > 0 && polygon_last_time_ > 0 &&
                       event.timestamp >= polygon_last_time_ && event.timestamp - polygon_last_time_ <= 0.4 &&
                       std::hypot(event.x - polygon_last_x_, event.y - polygon_last_y_) <= 4) {
                finish_polygon();
                return true;
            }
            if (polygon_path_.size() >= 4096) {
                if (status) status("The polygon lasso path has too many points");
                cancel();
                return true;
            }
            polygon_path_.push_back(point);
            polygon_cursor_ = point;
            polygon_last_time_ = event.timestamp; polygon_last_x_ = event.x; polygon_last_y_ = event.y;
            render();
            return true;
        }
        if (event.kind == K::pointer_up && !drag_) return true;
        if (event.kind == K::pointer_move && polygon_active_ && !drag_) {
            polygon_cursor_ = world(event.x, event.y);
            render();
            return true;
        }
    }
    if (event.kind == K::pointer_down)
    {
        if (event.buttons && !(event.buttons & 1) && !(event.buttons & 4))
            return false;
        down_ = world(event.x, event.y);
        snap_preview_.reset();
        snap_layer_snapshot_.reset();
        smart_guide_snapshot_.reset();smart_guide_bypass_=event.control || event.meta;
        last_ = {event.x, event.y};
        if(tool=="polygon" || tool=="rectangle" || tool=="ellipse")polygon_regular_preview_=event.shift;
        zooming_ = tool == "zoom" || (space_ && (event.control || event.meta));
        panning_ = (space_ && !zooming_) || tool == "pan" || (event.buttons & 4);
        drag_ = true;
        if (panning_ || zooming_)
            return true;
        if (pattern_preview_) {
            const auto& extent=artwork_->document().extent;
            const auto x=periodic_coordinate(down_.x,extent.width),y=periodic_coordinate(down_.y,extent.height);
            if (!x || !y) {drag_=false;report_error("Invalid pattern coordinate");return true;}
            pattern_gesture_offset_={down_.x-*x,down_.y-*y};
            down_={*x,*y};
        }
        if ((artwork_->layer_mask_selected() || artwork_->group_mask_selected()) && !quick_mask_ &&
            (tool == "fill" || tool == "gradient" || tool == "line" || tool == "rectangle" ||
             tool == "ellipse" || tool == "polygon" || tool == "text" || tool == "clone-stamp")) {
            drag_ = false;
            if (status) status("Use a brush or eraser to edit the layer mask");
            return true;
        }
        if (!quick_mask_ && (tool == "fill" || tool == "gradient" || tool == "line" ||
            tool == "rectangle" || tool == "ellipse" || tool == "polygon" || tool == "text" ||
            tool == "clone-stamp")) {
            if (!artwork_->select_canvas_at(down_, static_cast<FrameIndex>(frame_))) {
                drag_ = false;
                report_error(artwork_->error());
                return true;
            }
        }
        if (!quick_mask_ && (snap_point_tool(tool) || tool == "crop") && !prepare_layer_snap({})) {
            drag_ = false;
            return true;
        }
        if (!quick_mask_ && snap_point_tool(tool)) {
            const auto snapped = snapped_point(down_);
            if (!snapped) { drag_ = false; report_error(std::string(snapped.error())); return true; }
            down_ = *snapped;
            snap_preview_ = down_;
            prepare_smart_guides({});
        }
        if (tool == "perspective-crop") {
            if (artwork_->document().canvasMode != CanvasMode::Finite) {drag_=false;if(status)status("Perspective crop requires a finite canvas");return true;}
            if (perspective_ && artwork_->revision()!=crop_revision_) {cancel();report_error("The document changed; crop was canceled");return true;}
            const auto extent=artwork_->document().extent;auto point=down_;
            if(!std::isfinite(point.x)||!std::isfinite(point.y)) {drag_=false;if(status)status("Invalid crop point");return true;}
            point.x=std::clamp(point.x,0.,double(extent.width));point.y=std::clamp(point.y,0.,double(extent.height));
            perspective_saved_=perspective_;crop_drag_start_=point;perspective_drag_=-2;
            if(perspective_) {
                std::size_t nearest=0;double distance=std::numeric_limits<double>::infinity();
                double left=extent.width,right=0,top=extent.height,bottom=0;
                // Handles have a screen-space hit radius even when document pixels are not square.
                for(std::size_t i=0;i<4;++i){const auto& p=(*perspective_)[i];const auto d=std::hypot((point.x-p.x)*horizontal_scale(),(point.y-p.y)*viewport_.scale);if(d<distance){distance=d;nearest=i;}left=std::min(left,p.x);right=std::max(right,p.x);top=std::min(top,p.y);bottom=std::max(bottom,p.y);}
                if(distance<=Metric::space6) perspective_drag_=int(nearest);
                else if(point.x>=left&&point.x<=right&&point.y>=top&&point.y<=bottom) perspective_drag_=-1;
                else perspective_=std::array<Point,4>{point,point,point,point};
            } else {perspective_=std::array<Point,4>{point,point,point,point};crop_revision_=artwork_->revision();}
            crop_anchor_=point;render();return true;
        }
        if (tool == "crop") {
            if (artwork_->document().canvasMode != CanvasMode::Finite) {drag_=false;if(status)status("Crop requires a finite canvas");return true;}
            if (crop_ && artwork_->revision()!=crop_revision_) {cancel();report_error("The document changed; crop was canceled");return true;}
            const auto extent=artwork_->document().extent;auto point=down_;
            if(!std::isfinite(point.x) || !std::isfinite(point.y)) {drag_=false;if(status)status("Invalid crop point");return true;}
            point.x=std::clamp(point.x,0.,double(extent.width));point.y=std::clamp(point.y,0.,double(extent.height));
            crop_saved_=crop_;crop_drag_start_=point;crop_drag_=CropDrag::Resize;
            const auto start_crop = [&]() {
                const auto snapped = snapped_point(point);
                if (!snapped) {
                    drag_=false; crop_saved_.reset(); crop_drag_=CropDrag::None;
                    report_error(std::string(snapped.error())); return false;
                }
                point.x=std::clamp(snapped->x,0.,double(extent.width));
                point.y=std::clamp(snapped->y,0.,double(extent.height));
                crop_=CropRect{point.x,point.y,point.x,point.y};
                crop_anchor_=point;crop_revision_=artwork_->revision();return true;
            };
            if (crop_) {
                const auto old=*crop_;
                const std::array<Point,4> corners{{{old.left,old.top},{old.right,old.top},{old.right,old.bottom},{old.left,old.bottom}}};
                std::size_t nearest=0;double distance=std::numeric_limits<double>::infinity();
                // Keep the same screen-space target size on both corrected axes.
                for(std::size_t i=0;i<corners.size();++i){const auto d=std::hypot((point.x-corners[i].x)*horizontal_scale(),(point.y-corners[i].y)*viewport_.scale);if(d<distance){distance=d;nearest=i;}}
                if(distance<=Metric::space6) crop_anchor_=corners[(nearest+2)%4];
                else if(point.x>=old.left&&point.x<=old.right&&point.y>=old.top&&point.y<=old.bottom) {crop_drag_=CropDrag::Move;crop_anchor_=point;}
                else if (!start_crop()) return true;
            } else if (!start_crop()) return true;
            render();return true;
        }
        if (quick_mask_)
        {
            if (tool != "brush" && tool != "eraser") { drag_=false; if(status) status("Use a brush or eraser in quick mask"); return true; }
            BitmapBrush brush=settings;brush.size=brush_size;brush.opacity=opacity;
            auto sample=stroke_sample(event,down_,true);const auto origin=canvasOrigin(artwork_->document());
            if(!quick_mask_->tiled()) {sample.position.x-=origin.x;sample.position.y-=origin.y;}
            const bool subtract=tool=="brush" && event.device!=ii::gui::PointerDevice::eraser;
            if (!quick_mask_->begin(sample,brush,subtract)) { drag_=false; report_error(quick_mask_->error()); }
            airbrush_stroke_ = drag_ && brush.engineState && brush.engineState->rasterizer.airbrushEnabled;
            if (airbrush_stroke_) ++airbrush_generation_;
            render();return true;
        }
        if (tool == "clone-stamp") {
            const auto& doc=artwork_->document();const auto x=std::floor(down_.x),y=std::floor(down_.y);
            if(!std::isfinite(x)||!std::isfinite(y)||x<0||y<0||x>=doc.extent.width||y>=doc.extent.height){drag_=false;if(status)status("Choose a point inside the canvas");return true;}
            if(event.alt) {clone_source_=Point{x,y};clone_source_extent_=doc.extent;clone_source_layer_=artwork_->selected();clone_document_=artwork_->recovery();clone_aligned_offset_.reset();drag_=false;if(status)status("Clone source set");return true;}
            const auto sourcePresent=std::ranges::any_of(doc.layers,[&](const auto& item){return layerProperties(item).id==clone_source_layer_;});
            if(!clone_source_ || !sourcePresent || clone_source_extent_!=doc.extent || clone_document_!=artwork_->recovery()){clone_source_.reset();clone_aligned_offset_.reset();drag_=false;if(status)status("Alt-click to set a clone source");return true;}
            const auto dx=std::int64_t(clone_source_->x)-std::int64_t(x),dy=std::int64_t(clone_source_->y)-std::int64_t(y);
            if(dx<std::numeric_limits<int>::min() || dx>std::numeric_limits<int>::max() || dy<std::numeric_limits<int>::min() || dy>std::numeric_limits<int>::max()){drag_=false;if(status)status("Clone source is out of range");return true;}
            clone_offset_=clone_aligned && clone_aligned_offset_ ? *clone_aligned_offset_ : CanvasOrigin{int(dx),int(dy)};
            ::RasterLayer reference;if(!artwork_->clone_reference(static_cast<FrameIndex>(frame_),clone_current_layer,reference)){drag_=false;report_error(artwork_->error());return true;}
            try {RasterMask empty{doc.extent,std::vector<std::uint8_t>(std::size_t(doc.extent.width)*doc.extent.height,0)};std::string error;
                clone_mask_=QuickMask::create(doc.extent,&empty,error);if(!clone_mask_){drag_=false;report_error(error);return true;}
                clone_reference_=std::move(reference);clone_revision_=artwork_->revision();clone_selected_=artwork_->selected();clone_selection_=artwork_->selection_mask_handle();clone_tiled_selection_=artwork_->tiled_selection_handle();
                BitmapBrush brush=settings;brush.size=brush_size;brush.opacity=opacity;
                if(!clone_mask_->begin(stroke_sample(event,down_,true),brush,false)){auto message=clone_mask_->error();clone_mask_.reset();clone_reference_.reset();drag_=false;report_error(message);return true;}
            } catch(const std::bad_alloc&) {clone_mask_.reset();clone_reference_.reset();drag_=false;report_error("Insufficient memory for clone stroke");return true;}
            render();return true;
        }
        if (tool == "magic-wand")
        {
            drag_ = false;
            const auto op = event.shift && event.alt ? MaskOperation::Intersect : event.shift ? MaskOperation::Add : event.alt ? MaskOperation::Subtract : MaskOperation::Replace;
            if (!artwork_->set_wand_selection(down_, static_cast<FrameIndex>(frame_), wand_tolerance,
                                             wand_contiguous, op, wand_current_layer, {selection_antialias, selection_feather}))
                                                 report_error(artwork_->error());
            render();
            return true;
        }
        if (tool == "eyedropper")
        {
            drag_ = false;
            brush_pointer_ = BrushPointerGesture{BrushPointerGesture::Mode::sample_color,
                                                 {event.x, event.y}, brush_size, settings.hardness * 100,
                                                 event.device, event.device_id};
            sample_canvas_color(down_);
            return true;
        }
        if (tool == "rect-marquee" || tool == "ellipse-marquee") return true;
        if (tool == "lasso") { lasso_path_.clear(); lasso_path_.push_back(down_); return true; }
        if (tool == "select")
        {
            selecting_ = hit(down_);
            if (selecting_ && snap_settings.enabled && (snap_settings.layers || snap_settings.slices || snap_settings.guides) && !event.shift && !event.alt) {
                try {
                    const auto selected = artwork_->linked_transform_layers();
                    if (event.control || event.meta)
                        snap_layer_snapshot_ = LayerSnapSnapshot{{}, artwork_->revision(), frame_, selected, false};
                    else if (!prepare_layer_snap(selected)) { drag_ = selecting_ = false; return true; }
                } catch (const std::bad_alloc&) {
                    drag_ = selecting_ = false;
                    report_error("Insufficient memory to prepare moving layer targets");
                }
            }
            if (selecting_ && !event.shift && !event.alt && smart_guides_visible && extras) {
                try {const auto selected=artwork_->linked_transform_layers();prepare_smart_guides(selected);}
                catch (...) {smart_guide_snapshot_.reset();}
            }
            return true;
        }
        if (tool == "brush" || tool == "eraser")
        {
            // A lost release can be followed by a new pointer-down. Present
            // the canceled stroke's damage before begin_input resets it or
            // changes the transform used to map that damage to the canvas.
            if (artwork_->stroke_active()) {
                stroke_profile_.cancel();
                artwork_->cancel();
                schedule_stroke_render();
            }
            // Canvas hit testing may otherwise replace the selected group
            // with a projected child before Artwork validates the paint target.
            const auto nodes=artwork_->selected_layer_nodes();
            if (!artwork_->group_mask_selected() && std::ranges::any_of(nodes,[&](const auto& id) {
                    return artwork_->document().relations.groups.find(id)!=nullptr;
                })) {
                drag_=false;
                report_error("Select a layer before painting");
                return true;
            }
            if (!artwork_->group_mask_selected() && !artwork_->select_canvas_at(down_, static_cast<FrameIndex>(frame_))) {
                drag_ = false;
                report_error(artwork_->error());
                return true;
            }
            BitmapBrush brush = settings;
            brush.argb = color;
            brush.size = brush_size;
            brush.opacity = opacity;
            brush.eraser = tool == "eraser" || event.device == ii::gui::PointerDevice::eraser;
            if (mixer_brush && !brush.eraser) {
                if (!mixer_reservoir_initialized_ || mixer_load_after) {
                    mixer_reservoir_ = color;
                    mixer_reservoir_initialized_ = true;
                }
                brush.argb = mixer_reservoir_;
            }
            if (pencil_auto_erase && !brush.eraser && brush.engineState) {
                const auto under = renderFrameRegion(artwork_->document(), frame_,
                    {{int(std::floor(down_.x)), int(std::floor(down_.y))}, {1, 1}}, {1, 1});
                if (under.ok() && !under.pixels.pixels.empty()) {
                    const auto pixel = under.pixels.pixels.front();
                    if ((pixel >> 24) != 0 && (pixel & 0xffffffU) == (brush.argb & 0xffffffU))
                        brush.argb = brush.engineState->rasterizer.color.secondaryArgb;
                }
            }
            auto taper_options = taper;
            if (artwork_->document().canvasMode != CanvasMode::Finite && taper_options.strength > 0 &&
                taper_options.minimum < 1 && (taper_options.start > 0 || taper_options.end > 0)) {
                taper_options.strength = 0;
                if (status) status("Whole-stroke taper is not yet available for infinite canvases");
            }
#if CONGREGATION_LAYER_SLICE_API
            const auto* selected_item=findLayer(artwork_->document(),artwork_->selected());
            const auto* selected_source=selected_item ? staticLayerSource(*selected_item) : nullptr;
            const auto* selected_raster=selected_source ? findRasterAsset(artwork_->document(),selected_source->assetId) : nullptr;
            if(!artwork_->layer_mask_selected() && !artwork_->group_mask_selected() && selected_raster && selected_raster->scene3D) {
                if(!scene_3d_paint_requested || !scene_3d_paint_allowed || !scene_3d_paint_allowed() ||
                   !scene_3d_stroke_maximum_pixels || pattern_preview_ || mixer_brush ||
                   (taper_options.strength>0 && taper_options.minimum<1 && (taper_options.start>0 || taper_options.end>0))) {
                    drag_=false;report_error("The selected 3D layer cannot use these brush options");return true;
                }
                auto started=begin_scene_3d_stroke(artwork_->document(),artwork_->selected(),static_cast<FrameIndex>(frame_),
                    artwork_->selection_mask_handle(),artwork_->tiled_selection_handle(),stroke_sample(event,down_,true),
                    brush,scene_3d_stroke_maximum_pixels);
                if(!started) {drag_=false;report_error(started.error());return true;}
                scene_3d_stroke_=std::move(*started);scene_3d_stroke_document_=artwork_->recovery();
                scene_3d_stroke_revision_=artwork_->revision();scene_3d_stroke_generation_=artwork_->history_generation();
                scene_3d_stroke_epoch_=scene_3d_stroke_epoch_==std::numeric_limits<std::uint64_t>::max() ? 1 : scene_3d_stroke_epoch_+1;
                airbrush_stroke_=!brush.eraser && brush.engineState && brush.engineState->rasterizer.airbrushEnabled;
                if(airbrush_stroke_)++airbrush_generation_;
                if(scene_3d_preview_changed)scene_3d_preview_changed();
                return true;
            }
#endif
            const bool profiling = stroke_profile_.enabled();
            StrokeInputSample input_profile;
            const auto profile_start = profiling ? ProfileClock::now() : ProfileClock::time_point{};
            const auto ok = artwork_->begin_input(stroke_sample(event, down_, true), brush,
                                                 static_cast<FrameIndex>(frame_), taper_options,
                                                 profiling ? &input_profile : nullptr,
                                                 mixer_brush && mixer_sample_all_layers,pattern_preview_);
            active_mixer_stroke_ = ok && mixer_brush && !brush.eraser;
            if (ok && profiling) {
                stroke_profile_.begin(profile_elapsed(profile_start), event.timestamp);
                stroke_profile_.input(input_profile);
            }
            if (!ok)
                report_error(artwork_->error());
            airbrush_stroke_ = ok && !brush.eraser && brush.engineState && brush.engineState->rasterizer.airbrushEnabled;
            if (airbrush_stroke_) ++airbrush_generation_;
            schedule_stroke_render();
            return true;
        }
        if (tool == "text")
        {
            drag_ = false;
#if defined(IISHAREDCANVAS_TEXT_LAYER_API) && CONGREGATION_LAYER_SLICE_API
            TextRasterSource source{text,"Pretendard",std::max(12.,brush_size*3),color};
            auto pixels=render_text_layer(source,1024,256,artwork_->history_budget()/sizeof(std::uint32_t));
            if (!pixels) {report_error(pixels.error());return true;}
            if (!artwork_->import_pixels(std::move(*pixels),"Text: "+text,down_.x,down_.y,std::nullopt,std::move(source)))
                report_error(artwork_->error());
#else
            const auto linear = [](unsigned v)
            {
                const auto n = v / 255.f;
                return n <= .04045f ? n / 12.92f : std::pow((n + .055f) / 1.055f, 2.4f);
            };
            ii::gui::TextRun run{.bounds = {0, 0, 1024, 256},
                                 .text = text,
                                 .color = {linear((color >> 16) & 255), linear((color >> 8) & 255),
                                           linear(color & 255), float((color >> 24) & 255) / 255},
                                 .font_size = float(std::max(12., brush_size * 3)),
                                 .font_family = "Pretendard"};
            auto bitmap = ii::gui::render_text(run);
            if (!bitmap)
                return std::unexpected(bitmap.error());
            auto pixels = makeRasterLayer(bitmap->width, bitmap->height, 0);
            for (std::size_t i = 0; i < pixels.pixels.size(); ++i)
            {
                auto* p = bitmap->rgba.data() + i * 4;
                pixels.pixels[i] = (std::uint32_t(p[3]) << 24) | (std::uint32_t(p[0]) << 16) |
                                   (std::uint32_t(p[1]) << 8) | p[2];
            }
            if (!artwork_->import_pixels(std::move(pixels), "Text: " + text, down_.x, down_.y))
                report_error(artwork_->error());
#endif
            drag_ = false;
            return true;
        }
        if (tool == "fill")
        {
            drag_ = false;
            if (!artwork_->fill_at(down_, color, static_cast<FrameIndex>(frame_),
                                  {fill_tolerance, fill_contiguous, fill_current_layer, fill_target_current, fill_preserve_alpha, fill_antialias}))
                                      report_error(artwork_->error());
            drag_ = false;
            return true;
        }
        return true;
    }
    if (event.kind == K::pointer_move && drag_)
    {
        smart_guide_bypass_=event.control || event.meta;
        if (zooming_)
        {
            zoom(std::exp((event.x - last_.x - event.y + last_.y) * .006), last_.x, last_.y);
        }
        else if (panning_)
        {
            fitted_=false;
            viewport_.x += (view_flipped_ ? -1 : 1) * (event.x - last_.x);
            viewport_.y += event.y - last_.y;
        }
        else if (tool == "perspective-crop" && perspective_drag_!=-3)
        {
            update_perspective(world(event.x,event.y));
        }
        else if (tool == "crop" && crop_drag_!=CropDrag::None)
        {
            if (!update_crop(world(event.x,event.y))) { cancel(); return true; }
        }
        else if (tool == "lasso")
        {
            if (std::hypot(event.x - last_.x, event.y - last_.y) >= 0.5) {
                if (lasso_path_.size() >= 4096) {
                    if (status) status("The lasso path has too many points");
                    cancel(); return true;
                }
                lasso_path_.push_back(world(event.x, event.y));
            }
        }
        else if (clone_mask_ && clone_mask_->stroke_active()) {
            if(artwork_->recovery()!=clone_document_ || artwork_->revision()!=clone_revision_ || artwork_->selected()!=clone_selected_ || artwork_->selection_mask_handle()!=clone_selection_ || artwork_->tiled_selection_handle()!=clone_tiled_selection_) {cancel();report_error("The document or selection changed; clone was canceled");return true;}
            if(!clone_mask_->extend(stroke_sample(event,world(event.x,event.y),false))){auto message=clone_mask_->error();cancel();report_error(message);return true;}
        }
        else if (quick_mask_ && quick_mask_->stroke_active())
        {
            auto point=world(event.x,event.y);auto sample=stroke_sample(event,point,false);const auto origin=canvasOrigin(artwork_->document());
            if(!quick_mask_->tiled()) {sample.position.x-=origin.x;sample.position.y-=origin.y;}
            if (!quick_mask_->extend(sample))
                report_error(quick_mask_->error());
        }
#if CONGREGATION_LAYER_SLICE_API
        else if(scene_3d_stroke_) {
            if(!scene_3d_stroke_current()) {cancel();report_error("The 3D layer or selection changed during the stroke");return true;}
            auto updated=advance_scene_3d_stroke(*scene_3d_stroke_,stroke_sample(event,world(event.x,event.y),false),false);
            if(!updated) {const auto message=updated.error();cancel();report_error(message);return true;}
            if(scene_3d_preview_changed)scene_3d_preview_changed();
            last_={event.x,event.y};return true;
        }
#endif
        else if (artwork_->stroke_active())
        {
            auto point = world(event.x, event.y);
            if (pattern_preview_) {point.x-=pattern_gesture_offset_.x;point.y-=pattern_gesture_offset_.y;}
            const bool profiling = stroke_profile_.active();
            StrokeInputSample input_profile;
            const auto profile_start = profiling ? ProfileClock::now() : ProfileClock::time_point{};
            const bool extended = artwork_->extend_input(stroke_sample(event, point, false),
                                                        profiling ? &input_profile : nullptr);
            if (profiling) {
                stroke_profile_.move(profile_elapsed(profile_start), event.timestamp);
                stroke_profile_.input(input_profile);
            }
            if (!extended) {
                stroke_profile_.cancel();
                report_error(artwork_->error());
            }
            last_ = {event.x, event.y};
            schedule_stroke_render();
            return true;
        }
        if (!panning_ && !zooming_ && !quick_mask_ && snap_point_tool(tool)) {
            const auto snapped = snapped_point(world(event.x, event.y));
            if (!snapped) { cancel(); report_error(std::string(snapped.error())); return true; }
            snap_preview_ = *snapped;
        }
        last_ = {event.x, event.y};
        if(tool=="polygon" || tool=="rectangle" || tool=="ellipse")polygon_regular_preview_=event.shift;
        render();
        return true;
    }
    if (event.kind == K::pointer_up && drag_)
    {
        // Every return from this gesture releases its detached layer targets.
        struct ReleaseLayerSnapshot final {
            std::optional<LayerSnapSnapshot>& value;
            ~ReleaseLayerSnapshot() { value.reset(); }
        } release_layer_snapshot{snap_layer_snapshot_};
        auto point = world(event.x, event.y);
        const bool was_pan = panning_ || zooming_;
        if (!was_pan && pattern_preview_ && artwork_->stroke_active()) {
            point.x-=pattern_gesture_offset_.x;point.y-=pattern_gesture_offset_.y;
        }
        drag_ = panning_ = zooming_ = false;
        smart_guide_snapshot_.reset();
        if (!was_pan && !quick_mask_ && snap_point_tool(tool)) {
            const auto snapped = snapped_point(point);
            if (!snapped) { cancel(); report_error(std::string(snapped.error())); return true; }
            point = *snapped;
        }
        snap_preview_.reset();
        if (!was_pan && tool == "perspective-crop" && perspective_drag_!=-3)
        {
            update_perspective(point);perspective_drag_=-3;perspective_saved_.reset();render();return true;
        }
        if (!was_pan && tool == "crop" && crop_drag_!=CropDrag::None)
        {
            if (!update_crop(point)) { cancel(); return true; }
            crop_drag_=CropDrag::None;crop_saved_.reset();render();return true;
        }
        if (!was_pan && clone_mask_) {
            const bool valid=artwork_->recovery()==clone_document_ && artwork_->revision()==clone_revision_ && artwork_->selected()==clone_selected_ && artwork_->selection_mask_handle()==clone_selection_ && artwork_->tiled_selection_handle()==clone_tiled_selection_;
            if(!valid) {report_error("The document or selection changed; clone was canceled");}
            else if(!clone_mask_->end(stroke_sample(event,point,false))) {report_error(clone_mask_->error());}
            else if(auto mask=clone_mask_->mask();!mask) {report_error("Cannot read the clone stroke mask");}
            else if(!artwork_->clone_stamp(*clone_reference_,*mask,clone_offset_,static_cast<FrameIndex>(frame_))) {report_error(artwork_->error());}
            else if(clone_aligned)clone_aligned_offset_=clone_offset_;
            clone_mask_.reset();clone_reference_.reset();clone_selection_.reset();clone_tiled_selection_.reset();render();return true;
        }
#if CONGREGATION_LAYER_SLICE_API
        if(!was_pan && scene_3d_stroke_) {
            if(!scene_3d_stroke_current()) {
                scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
                report_error("The 3D layer or selection changed during the stroke");render();return true;
            }
            auto finished=advance_scene_3d_stroke(*scene_3d_stroke_,stroke_sample(event,point,false),true);
            if(!finished) {
                const auto message=finished.error();scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
                report_error(message);render();return true;
            }
            auto pixels=finish_scene_3d_stroke(*scene_3d_stroke_);
            if(!pixels) {
                const auto message=pixels.error();scene_3d_stroke_.reset();scene_3d_stroke_document_.clear();clear_scene_3d_live_preview();
                report_error(message);render();return true;
            }
            auto stroke=std::move(scene_3d_stroke_);scene_3d_stroke_document_.clear();airbrush_stroke_=false;clear_scene_3d_live_preview();
            if(scene_3d_paint_requested)scene_3d_paint_requested(std::move(stroke),std::move(*pixels));
            render();return true;
        }
#endif
        if (!was_pan && quick_mask_)
        {
            if (quick_mask_->stroke_active()) {
                auto sample=stroke_sample(event,point,false);const auto origin=canvasOrigin(artwork_->document());
                if(!quick_mask_->tiled()) {sample.position.x-=origin.x;sample.position.y-=origin.y;}
                if (!quick_mask_->end(sample))
                    report_error(quick_mask_->error());
            }
            render();return true;
        }
        if (artwork_->stroke_active())
        {
            const bool profiling = stroke_profile_.active();
            StrokeInputSample input_profile;
            const auto profile_start = profiling ? ProfileClock::now() : ProfileClock::time_point{};
            struct CommitGuard {
                bool& flag;
                explicit CommitGuard(bool& value) : flag(value) { flag = true; }
                ~CommitGuard() { flag = false; }
            };
            bool ok;
            {
                CommitGuard guard(committing_stroke_);
                ok = artwork_->end_input(stroke_sample(event, point, false), profiling ? &input_profile : nullptr);
            }
            if (profiling) {
                stroke_profile_.input(input_profile);
                report_stroke_profile(stroke_profile_.finish(profile_elapsed(profile_start), ok));
            }
            if (!ok)
                report_error(artwork_->error());
            if (ok && active_mixer_stroke_) {
                if (mixer_clean_after) mixer_reservoir_ = 0;
                else {
                    auto picked_point=point;
                    if (pattern_preview_) {
                        const auto& extent=artwork_->document().extent;
                        const auto x=periodic_coordinate(point.x,extent.width),y=periodic_coordinate(point.y,extent.height);
                        if (x && y) picked_point={*x,*y};
                    }
                    const auto picked = renderFrameRegion(artwork_->document(),frame_,
                        {{int(std::floor(picked_point.x)),int(std::floor(picked_point.y))},{1,1}},{1,1});
                    if (picked.ok() && !picked.pixels.pixels.empty() && (picked.pixels.pixels.front() >> 24))
                        mixer_reservoir_ = picked.pixels.pixels.front();
                }
                if (mixer_load_after) mixer_reservoir_ = color;
            }
            active_mixer_stroke_ = false;
            schedule_stroke_render();
            return true;
        }
        else if (selecting_)
        {
            selecting_ = false;
            // A single selected row may still move a multi-layer link component.
            const auto selected = artwork_->linked_transform_layers();
            if (snap_layer_snapshot_ && (snap_layer_snapshot_->revision != artwork_->revision() ||
                snap_layer_snapshot_->frame != frame_ || !std::ranges::equal(snap_layer_snapshot_->excluded, selected))) {
                report_error("The document, frame or moving layers changed during layer snapping");
                render(); return true;
            }
            if (!event.shift && !event.alt) {
                if (!event.control && !event.meta && snap_layer_snapshot_ && !snap_layer_snapshot_->targets_ready) {
                    if (!prepare_layer_snap(selected)) { render(); return true; }
                }
                const auto snapped = snapped_layer_point(point, selected, event.control || event.meta);
                if (!snapped) { report_error(snapped.error()); render(); return true; }
                point = *snapped;
            }
            if ((!event.shift && !event.alt) || selected.size() > 1 || !artwork_->linked_transform_groups().empty()) {
                if (event.shift || event.alt) report_error("Select one layer for this interactive transform");
                else if (!artwork_->translate_selected_layers(point.x - down_.x, point.y - down_.y))
                    report_error(artwork_->error());
            } else for (const auto& value : artwork_->document().layers)
                if (layerProperties(value).id == artwork_->selected())
                {
                    auto transform = layerProperties(value).transform;
                    if (event.shift || event.alt)
                    {
                        double w = artwork_->document().extent.width,
                               h = artwork_->document().extent.height;
                        if (auto* source = staticLayerSource(value))
                            if (auto* asset = findAsset(artwork_->document(), source->assetId))
                                std::visit(
                                    [&](const auto& data)
                                    {
                                        using T = std::decay_t<decltype(data)>;
                                        if constexpr (std::same_as<T, RasterAsset>)
                                        {
                                            w = data.pixels.width;
                                            h = data.pixels.height;
                                        }
                                        else if constexpr (std::same_as<T, VectorAsset>)
                                        {
                                            w = data.viewport.width;
                                            h = data.viewport.height;
                                        }
                                    },
                                    *asset);
                        const auto cx = transform.m11 * w / 2 + transform.m21 * h / 2 +
                                        transform.translationX,
                                   cy = transform.m12 * w / 2 + transform.m22 * h / 2 +
                                        transform.translationY;
                        const auto angle = event.alt ? std::atan2(point.y - cy, point.x - cx) -
                                                           std::atan2(down_.y - cy, down_.x - cx)
                                                     : 0.;
                        const auto factor =
                            event.shift ? std::clamp(std::hypot(point.x - cx, point.y - cy) /
                                                         std::max(1., std::hypot(down_.x - cx,
                                                                                 down_.y - cy)),
                                                     .05, 20.)
                                        : 1.;
                        const auto a = std::cos(angle) * factor, b = std::sin(angle) * factor;
                        const auto old = transform;
                        transform.m11 = a * old.m11 - b * old.m12;
                        transform.m12 = b * old.m11 + a * old.m12;
                        transform.m21 = a * old.m21 - b * old.m22;
                        transform.m22 = b * old.m21 + a * old.m22;
                        transform.translationX = cx - transform.m11 * w / 2 - transform.m21 * h / 2;
                        transform.translationY = cy - transform.m12 * w / 2 - transform.m22 * h / 2;
                    }
                    if (!artwork_->transform(transform)) report_error(artwork_->error());
                    break;
                }
        }
        else if (!was_pan && tool == "gradient")
        {
            if (std::hypot(point.x - down_.x, point.y - down_.y) > 1e-9) {
                GradientDefinition gradient;
                gradient.start = down_; gradient.end = point;
                gradient.stops = gradient_stops.empty() ? std::vector<GradientStop>{{0, color}, {1, color & 0x00ffffffU}} : gradient_stops;
                gradient.kind = gradient_kind; gradient.spread = gradient_spread;
                gradient.opacity = opacity;
                if (!artwork_->gradient(std::move(gradient), static_cast<FrameIndex>(frame_), gradient_blend))
                    report_error(artwork_->error());
            }
        }
        else if (!was_pan && tool == "lasso")
        {
            if (lasso_path_.size() >= 4096) {
                lasso_path_.clear();
                if (status) status("The lasso path has too many points");
                render(); return true;
            }
            lasso_path_.push_back(point);
            const auto op = event.shift && event.alt ? MaskOperation::Intersect : event.shift ? MaskOperation::Add : event.alt ? MaskOperation::Subtract : MaskOperation::Replace;
            if (lasso_path_.size() < 3) { if (status) status("The lasso needs at least three points"); }
            else if (!artwork_->set_polygon_selection(lasso_path_, op, {selection_antialias, selection_feather}))
                report_error(artwork_->error());
            lasso_path_.clear();
        }
        else if (!was_pan && (tool == "rect-marquee" || tool == "ellipse-marquee"))
        {
            const auto shape = tool == "rect-marquee" ? SelectionGeometry::Rectangle : SelectionGeometry::Ellipse;
            const auto op = event.shift && event.alt ? MaskOperation::Intersect : event.shift ? MaskOperation::Add : event.alt ? MaskOperation::Subtract : MaskOperation::Replace;
            if (!artwork_->set_selection(shape, down_, point, op, {selection_antialias, selection_feather}))
                report_error(artwork_->error());
        }
        else if (!was_pan && tool != "brush" && tool != "eraser" && tool != "select" &&
                 tool != "text" && tool != "fill")
        {
            auto options=polygon_options;options.regular=options.regular || event.shift;
            bool applied;
            if(tool=="rectangle" || tool=="ellipse") {
                ShapeStyle style{options.from_center,options.regular,options.fill,options.outline,options.stroke_width,options.opacity};
                applied=artwork_->styled_shape(tool,down_,point,color,style,static_cast<FrameIndex>(frame_));
            } else applied=artwork_->shape(tool,down_,point,color,brush_size,event.shift,options,static_cast<FrameIndex>(frame_));
            if(!applied)
                report_error(artwork_->error());
        }
        render();
        return true;
    }
    return false;
}
} // namespace congregation::native

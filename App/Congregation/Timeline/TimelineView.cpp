#include "TimelineView.h"
#include "LayerGroupProjection.h"
#include "TimelineSnap.h"
#include "DocumentFrame.h"
#if CONGREGATION_LAYER_SLICE_API
#include "SequenceCommands.h"
#include "SequenceMove.h"
#endif
#if CONGREGATION_LAYER_NAME_FILTER
#include "LayerNameFilter.h"
#endif
#include "Shared/EditorLayout.h"
#include "Shared/Style.h"
#include "Shared/OwnedWidgetStyle.h"
#include <LVUI>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iiSDKCore>
#include <string_view>
#include <tuple>
#include <limits>
#include <unordered_map>
#include <utility>

namespace congregation::native
{
namespace
{
using namespace owned_widgets;
using ii::gui::Rect;
constexpr double columns = Metric::timelineColumnsWidth;
// Figma layer rows contain standard LVUI icon buttons at their intrinsic height.
constexpr double row_height = lvui::icon_button_defaults::extent;
constexpr double transport_height = Metric::size24;
constexpr double ruler_height = Metric::size44;
constexpr double timeline_padding = Metric::space4;
constexpr double timeline_height = transport_height + ruler_height + Metric::timelineBodyHeight +
                                   2 * timeline_padding;
constexpr double body_text_inset = (row_height - Metric::textBodyLineHeight) / 2.0;

// Shared geometry for the ruler, row cells and playhead hit testing. Short
// documents use the overview scale and continue into empty future frames.
struct TimelineGrid final
{
    TimelineGrid(const TimelinePosition& state, double width, double zoom)
        : time_width(std::max(1., width - columns)), rate(state.rate),
          visible_frames(std::max(2., std::max(state.duration, TimelinePosition{}.duration) * rate / zoom)),
          frame_width(time_width / visible_frames) {}

    [[nodiscard]] double x(double frame) const { return columns + frame * frame_width; }
    [[nodiscard]] double time_at(double x) const { return (x - columns) / (frame_width * rate); }

    // Group consecutive divisions in dense views and keep each mark on its grid.
    [[nodiscard]] std::int64_t stride(double divisions) const {
        const auto limit = std::clamp(time_width / Metric::stroke1, 1., 1000.);
        return std::max<std::int64_t>(1, std::int64_t(std::ceil(divisions / limit)));
    }

    double time_width, rate, visible_frames, frame_width;
};

void text(ii::gui::WidgetDrawing &d, Rect rect, std::string value,
          double size = Metric::textCaption, unsigned weight = Metric::weightRegular)
{
    d.texts.push_back({rect, std::move(value), editor::linear(ink), float(size), weight,
                       ii::gui::TextAlignment::left, "Pretendard", float(size), true});
}
void image(ii::gui::WidgetDrawing &d, Rect r, std::string_view name)
{
    d.images.push_back({r, take(lvui::native::design_icon_image_for_logical_size<ii::gui::CachedSvgDecoder>(name))});
}
void line(ii::gui::WidgetDrawing &d, Rect r,
          ii::gui::WidgetColor color = editor::detail_line_color())
{
    if (r.width <= 0 || r.height <= 0) return;
    const auto c = editor::linear(color);
    d.panels.push_back({r, c, c});
}
std::shared_ptr<const ii::gui::RasterImage> marker(const std::filesystem::path &root)
{
    const auto mask = take(ii::gui::svg_image(
        iiFileProvider::native::File::read(root / "playhead-marker.svg", 1024 * 1024),
        Metric::size44, Metric::size52));
    const auto color = take(ii::gui::svg_image(
        iiFileProvider::native::File::read(root / "playhead-line.svg", 1024 * 1024), Metric::size44,
        Metric::size52));
    auto pixels = std::vector<std::uint8_t>(color->rgba().begin(), color->rgba().end());
    // Exported SVGs supply geometry/coverage; the app token owns their color.
    const auto tint = Color::blue;
    const std::array channels{std::uint8_t(std::lround(tint.red * 255)),
                              std::uint8_t(std::lround(tint.green * 255)),
                              std::uint8_t(std::lround(tint.blue * 255))};
    for (std::size_t i = 0; i < pixels.size(); i += 4)
    {
        for (std::size_t channel = 0; channel < channels.size(); ++channel)
            pixels[i + channel] = channels[channel];
        pixels[i + 3] = std::uint8_t(
            std::lround(unsigned(pixels[i + 3]) * mask->rgba()[i + 3] / 255 * tint.alpha));
    }
    return take(ii::gui::rgba_image(Metric::size44, Metric::size52, std::move(pixels)));
}
} // namespace
TimelineView::TimelineView(std::shared_ptr<congregation::ui::EditorBackend> vm,
                           std::filesystem::path assets)
    : vm_(std::move(vm)), assets_(std::move(assets))
{
}
ii::gui::Widget TimelineView::build(ii::gui::WidgetBuilder &raw, ii::gui::Widget parent)
{
    using namespace owned_widgets;
    using A = congregation::ui::Action;
    Builder b(raw, "timeline/");
    const auto root =
        b.column(parent, "timeline", 0, timeline_height, Metric::space0, timeline_padding);
    borders(root, true, true);
    const auto weak = weak_from_this();
    good(raw.retain(bindings_));
    marker_ = marker(assets_);
    auto transport = b.row(root, "timeline-transport", 0, transport_height, Metric::space4);
    b.icon(transport, "timeline-undo", "generalundo", [vm = vm_] { vm->undo(); });
    b.icon(transport, "timeline-redo", "generalredo", [vm = vm_] { vm->redo(); });
    b.icon(transport, "previous-frame", "previous-frame",
           [vm = vm_] { if (vm->timeline->sequence.get().active) vm->timeline->playing(false);vm->timeline->advance(-1); });
    play_ = b.icon(transport, "timeline-play", "play",
                   [weak]
                   {
                       if (auto s = weak.lock())
                       {
                           s->vm_->timeline->playing(!s->vm_->timeline->state.get().playing);
                           s->last_frame_.reset();
                           good(s->body_.request_frames());
                       }
                   });
    b.icon(transport, "next-frame", "next-frame", [vm = vm_] {
        if (vm->timeline->sequence.get().active) vm->timeline->playing(false);vm->timeline->advance(1);
    });
    b.icon(transport, "onion-skin", "onion-skin");
    b.icon(transport, "timeline-add-keyframe", "add-keyframe");
    b.icon(transport, "timeline-remove-keyframe", "delete-keyframe");
    time_ = take(b.controls.input_field(transport, "timeline-time",
                                        {.text = vm_->timeline->time_text(),
                                         .read_only = true,
                                         .width = Metric::size100,
                                         .accessibility_name = "Elapsed time"}));
    auto start = take(b.controls.slider(transport, "timeline-start",
                                        {.minimum = 0,
                                         .maximum = 1,
                                         .value = 0,
                                         .width = Metric::size160,
                                         .accessibility_name = "Timeline zoom",
                                         .size = lvui::SliderSize::mini},
                                        [weak](double v)
                                        {
                                            if (auto s = weak.lock())
                                            {
                                                (void)s->vm_->timeline->set_zoom(1 + v * 7);
                                            }
                                        }));
    good(start.set_flex(1));
    good(bindings_->bind(start, vm_->timeline->zoom,
                         [start](Widget, const double &value)
                         { return start.set_value((value - 1.0) / 7.0); }));
    auto scale = take(b.controls.slider(
        transport, "timeline-scale",
        {.minimum = 0,
         .maximum = 1,
         .value = vm_->timeline->seconds() / vm_->timeline->state.get().duration,
         .width = Metric::size160,
         .accessibility_name = "Timeline position",
         .size = lvui::SliderSize::mini},
        [vm = vm_](double v) {
            if (vm->timeline->sequence.get().active) vm->timeline->playing(false);
            vm->timeline->scrub(v * vm->timeline->state.get().duration);
        }));
    good(scale.set_flex(1));
    good(bindings_->bind(scale, vm_->timeline->state,
                         [model = vm_->timeline, scale](Widget, const TimelinePosition &state)
                         { return scale.set_value(model->seconds() / state.duration); }));
#if CONGREGATION_LAYER_NAME_FILTER
    name_search_controls_ = b.row(transport, "layer-name-search", Metric::size160 + Metric::size24 + Metric::space4,
                                  transport_height, Metric::space4);
    name_search_field_ = take(b.controls.input_field(
        name_search_controls_, "layer-name-search-editor",
        {.placeholder = "Find layers", .width = Metric::size160, .accessibility_name = "Find layers by name"},
        [vm = vm_](std::string value) { vm->layer_name_search_query.set(std::move(value)); }));
    b.icon(name_search_controls_, "layer-name-search-close", "generalclose",
           [vm = vm_] {
               vm->layer_name_search_active.set(false);
               vm->layer_name_search_query.set(std::string{});
           });
    good(name_search_controls_.set_visible(false));
#endif
    b.space(transport);
    take(b.controls.dropdown_button(transport, "add-layer",
        {.tone = ii::gui::ButtonTone::borderless, .icon_name = "new-layer",
         .accessibility_name = "New layer", .icon_size = lvui::design_icon_default_extent, .icon_mode = true,
         .width = Metric::size36 + Metric::space4},
        [vm = vm_] { vm->open_new_layer_menu(); }));
    b.icon(transport, "duplicate-layer", "duplicate-layer", [vm = vm_] { vm->duplicate_layer(); });
    b.icon(transport, "layer-groups", "group-layer");
    b.icon(transport, "layer-mask", "layer-mask", [vm = vm_] { vm->create_layer_mask(); });
    b.icon(transport, "clipping-mask", "clipping-mask", [vm = vm_] { vm->toggle_clipping_mask(); });
    b.icon(transport, "layer-lock", "lock");
    b.icon(transport, "delete-layer", "delete", [vm = vm_] { vm->delete_timeline_target(); });
    b.icon(transport, "link-layers", "link-layers");
    auto snap_button=b.icon(transport, "timeline-snap", "snap", [vm = vm_] {
        vm->timeline->snap_enabled.set(!vm->timeline->snap_enabled.get());
    });
    good(bindings_->bind(snap_button.root(),vm_->timeline->snap_enabled,
        [snap_button](Widget,const bool& enabled) { return snap_button.set_segment_selected(enabled); }));
    b.icon(transport, "layer-stack", "panel-layers-stack",
           [weak]
           {
               if (auto s = weak.lock())
                   good(s->scroll_.set_scroll_offset(0));
           });
    b.icon(transport, "add-motion-keyframe", "add-keyframe");
    b.icon(transport, "remove-motion-keyframe", "delete-keyframe");
    b.icon(transport, "timeline-menu", "generalmoreVertical",
           [vm = vm_] { vm->option_tab.set(inspector_document); });
    ruler_ = take(b.controls.event_listener(
        root, "timeline-ruler", {Metric::size1361, ruler_height},
        [weak](const ii::gui::WidgetInput &e)
        {
            if (auto s = weak.lock())
                return s->input(e, true);
            return ii::core::Result<bool>{false};
        },
        [weak](Rect)
        {
            if (auto s = weak.lock())
                s->paint();
        }));
    scroll_ = take(raw.scroll_view(root, "timeline-scroll",
                                   {.height = Metric::timelineBodyHeight,
                                    .virtual_content_height = Metric::timelineBodyHeight}));
    good(scroll_.set_flex(1));
    body_ = take(b.controls.event_listener(
        scroll_, "layers", {Metric::size1361, Metric::timelineBodyHeight},
        [weak](const ii::gui::WidgetInput &e)
        {
            if (auto s = weak.lock())
                return s->input(e, false);
            return ii::core::Result<bool>{false};
        },
        [weak](Rect)
        {
            if (auto s = weak.lock())
                s->paint();
        }));
    // A bounded pool of independent retained rows lets one changed layer
    // update its own drawing without reconstructing every visible layer.
    const auto row_count = std::size_t(std::ceil(Metric::timelineBodyHeight / row_height)) + 2;
    row_slots_.reserve(row_count);
    slot_rows_.assign(row_count, std::numeric_limits<std::size_t>::max());
    for (std::size_t i = 0; i < row_count; ++i) {
        auto row = take(raw.absolute_stack(body_, "timeline/retained-row-" + std::to_string(i),
                                           {Metric::size1361, row_height}));
        good(row.set_visible(false));
        auto mask = b.icon(row, "timeline/row-mask-" + std::to_string(i), "layer-mask",
                           [weak, i] {
                               if (auto s = weak.lock(); s && i < s->slot_rows_.size()) {
                                   const auto index = s->slot_rows_[i];
                                   if (index < s->rows_.size() && (s->rows_[index].has_mask || s->rows_[index].has_group_mask))
                                       s->vm_->select_layer_mask(s->rows_[index].id);
                               }
                           });
        good(mask.root().set_frame({Metric::size216, 0, float(row_height), float(row_height)}));
        good(mask.root().set_visible(false));
        row_masks_.push_back(mask.root());
        auto expanded = b.icon(row, "timeline/row-expanded-" + std::to_string(i), "generalchevronDown",
                               [weak, i] { if (auto s = weak.lock()) s->toggle_group(i); });
        auto collapsed = b.icon(row, "timeline/row-collapsed-" + std::to_string(i), "generalchevronRight",
                                [weak, i] { if (auto s = weak.lock()) s->toggle_group(i); });
        good(expanded.root().set_visible(false));
        good(collapsed.root().set_visible(false));
        row_expand_open_.push_back(expanded.root());
        row_expand_closed_.push_back(collapsed.root());
        row_slots_.push_back(row);
    }
    playhead_ = take(raw.absolute_stack(body_, "timeline/body-playhead", {Metric::space2, Metric::timelineBodyHeight}));
    good(ruler_.set_clip_content(true));
    good(body_.set_clip_content(true));
    good(scroll_.set_scroll_handler(
        [weak](const ii::gui::ScrollViewport &viewport)
        {
            if (auto s = weak.lock())
            {
                s->offset_ = viewport.offset;
                s->paint();
            }
        }));
    good(bindings_->bind(root, vm_->timeline->state,
                         [weak](Widget, const TimelinePosition &) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock())
                             {
                                 if (s->time_)
                                     good(s->time_->set_text(s->vm_->timeline->time_text()));
                                 const auto &state = s->vm_->timeline->state.get();
                                 const auto timing = std::pair{state.rate, state.duration};
                                 s->paint(!s->row_timing_ || *s->row_timing_ != timing);
                             }
                             return {};
                         }));
    // Menu and slider share one view-model scale; a scale change redraws all
    // retained rows as well as the ruler and playhead on the owning UI thread.
    good(bindings_->bind(root, vm_->timeline->zoom,
                         [weak](Widget, const double &) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock()) s->paint();
                             return {};
                         }));
    good(bindings_->bind(root,vm_->timeline->sequence,
                         [weak](Widget,const SequenceWindowState&) -> ii::core::Result<void> {
                             if (auto view=weak.lock();view && view->sequence_mode_) view->paint();
                             return {};
                         }));
    good(bindings_->bind(root, vm_->selected_group,
                         [weak](Widget, const std::string&) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock()) {
                                 if (s->vm_->isolated_layer_filter.get()) s->update_visible_rows();
                                 else s->paint();
                             }
                             return {};
                         }));
    good(bindings_->bind(root, vm_->selected_group_ids,
                         [weak](Widget, const std::vector<std::string>&) -> ii::core::Result<void>
                         {
                             if (auto s=weak.lock()) {
                                 if (s->vm_->isolated_layer_filter.get()) s->update_visible_rows();
                                 else s->paint();
                             }
                             return {};
                         }));
    good(bindings_->bind(root, vm_->layer_mask_editing,
                         [weak](Widget, const bool&) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock()) s->paint();
                             return {};
                         }));
    good(bindings_->bind(root, vm_->isolated_layer_filter,
                         [weak](Widget, const bool&) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock()) s->update_visible_rows();
                             return {};
                         }));
#if CONGREGATION_LAYER_NAME_FILTER
    good(bindings_->bind(root, vm_->layer_name_search_active,
                         [weak](Widget, const bool& active) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock()) {
                                 good(s->name_search_controls_.set_visible(active));
                                 if (s->name_search_field_) {
                                     if (active) good(s->name_search_field_->focus());
                                     else good(s->name_search_field_->set_text(std::string{}));
                                 }
                                 s->update_visible_rows();
                             }
                             return {};
                         }));
    good(bindings_->bind(root, vm_->layer_name_search_query,
                         [weak](Widget, const std::string&) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock(); s && s->vm_->layer_name_search_active.get())
                                 s->update_visible_rows();
                             return {};
                         }));
    good(bindings_->bind(root, vm_->layer_name_search_focus,
                         [weak](Widget, const std::int64_t&) -> ii::core::Result<void>
                         {
                             if (auto s = weak.lock(); s && s->vm_->layer_name_search_active.get() && s->name_search_field_)
                                 good(s->name_search_field_->focus());
                             return {};
                         }));
#endif
    good(body_.set_frame_handler(
        [weak](ii::runtime::Clock::time_point now) -> ii::core::Result<bool>
        {
            auto s = weak.lock();
            if (!s || !s->vm_->timeline->state.get().playing)
                return false;
            // Keep the displayed playhead still until the explicit audio
            // worker has opened and primed the selected output device.
            if (s->vm_->timeline->sequence.get().active && s->vm_->timeline->sequence.get().audio_preparing) {
                s->last_frame_=now;return true;
            }
            const double rate = s->vm_->timeline->state.get().rate;
            if (!s->last_frame_)
                s->last_frame_ = now;
            auto elapsed = std::chrono::duration<double>(now - *s->last_frame_).count();
            if (elapsed >= 1 / rate)
            {
                const auto count = int(elapsed * rate);
                s->last_frame_ = now;
                s->vm_->timeline->advance(count);
            }
            return true;
        }));
    rename_ = take(b.controls.popover(root, "rename-layer",
                                      {.width = Metric::size300,
                                       .height = Metric::size98,
                                       .padding = Metric::space12,
                                       .placement = ii::gui::PopoverPlacement::centered}));
    auto form = b.column(rename_);
    b.label(form, "Rename layer", Metric::textBody, {}, Metric::weightSemiBold);
    rename_field_ = take(b.controls.input_field(
        form, "layer-name", {.width = Metric::size276, .accessibility_name = "Layer name"},
        [weak](std::string name)
        {
            if (auto s = weak.lock())
                s->rename_text_ = std::move(name);
        },
        [weak]
        {
            if (auto s = weak.lock())
                s->commit_rename();
        }));
    b.button(form, "commit-layer-name", "Rename",
             [weak]
             {
                 if (auto s = weak.lock())
                     s->commit_rename();
             });
    return root;
}
bool TimelineView::begin_rename()
{
    if (sequence_mode_) return false;
    if (selected_layers_.size() > 1) return false;
    const auto found = std::ranges::find(rows_, selected_, &Row::id);
    if (found == rows_.end() || !rename_field_)
        return false;
    rename_key_ = found->id;
    rename_original_ = rename_text_ = found->name;
    owned_widgets::good(rename_field_->set_text(rename_text_));
    owned_widgets::good(rename_.open_for(body_));
    owned_widgets::good(rename_field_->focus());
    return true;
}
// A selection or document replacement invalidates the pending input before
// the same layer identity could be interpreted in a different context.
void TimelineView::cancel_rename()
{
    if (rename_key_.empty()) return;
    rename_key_.clear();
    owned_widgets::good(rename_.close_popup());
}
void TimelineView::commit_rename()
{
    if (rename_text_.empty())
        return;
    const auto found = std::ranges::find(rows_, rename_key_, &Row::id);
    if (rename_key_.empty() || selected_ != rename_key_ || found == rows_.end() || found->name != rename_original_) {
        cancel_rename();
        return;
    }
    auto key = std::exchange(rename_key_, {});
    owned_widgets::good(rename_.close_popup());
    vm_->rename_layer(std::move(key), rename_text_);
}
void TimelineView::update_layer(Row &row, const iiSharedCanvas::Document &doc, const iiSharedCanvas::Layer &layer,
                                iiSharedCanvas::FrameIndex frame, bool force_pixels, bool update_keys)
{
    const auto &p = iiSharedCanvas::layerProperties(layer);
    row.id = p.id; row.name = p.name; row.opacity = p.opacity; row.visible = p.visible;
    row.has_mask = p.appearance.rasterMask.has_value();
    row.has_group_mask = false;row.has_group_vector_mask = false;
    row.mode = p.blendMode == RasterBlendMode::Multiply ? "Multiply" :
               p.blendMode == RasterBlendMode::Screen ? "Screen" : "Normal";
    const auto key = layer_preview_key(doc, layer, frame);
    row.content_frames = iiSharedCanvas::keyframedLayerSource(layer)
        ? p.frameRange
        : iiSharedCanvas::staticLayerTimelineRange(doc, layer);
    // A timed video clip occupies its active interval on the document timeline.
    if (std::holds_alternative<iiSharedCanvas::VideoLayer>(layer)) {
        const auto first = p.frameRange ? p.frameRange->firstFrame : 0;
        if (iiSharedCanvas::resolveAssetAt(doc, layer, first))
            row.content_frames = p.frameRange.value_or(
                iiSharedCanvas::LayerFrameRange{0, doc.timeline.frameCount - 1});
    }
    if (key != row.preview_key || force_pixels) {
        row.preview_key = key;
        row.preview = key ? render_layer_preview(doc, layer, frame) : nullptr;
    }
    if (update_keys) {
        row.keys.clear();
        for (const auto &f : doc.frames)
            if (std::ranges::any_of(f.keyframes, [&](const auto &k) { return k.layerId == row.id; }))
                row.keys.push_back(int(f.index));
    }
}
void TimelineView::update_group(Row& row, const iiSharedCanvas::LayerGroup& group)
{
    row.id = group.id;
    row.name = group.name;
    row.mode = group.mode == iiSharedCanvas::LayerGroupMode::PassThrough ? "Pass Through" : "Normal";
    row.visible = group.visible;
    row.group = true;
    row.has_mask = false;
    row.has_group_mask = group.mask.has_value();
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
    row.has_group_vector_mask = group.vectorMask.has_value();
#else
    row.has_group_vector_mask = false;
#endif
}
void TimelineView::toggle_group(std::size_t slot)
{
    if (slot >= slot_rows_.size() || slot_rows_[slot] >= rows_.size()) return;
    const auto& row = rows_[slot_rows_[slot]];
    if (!row.group) return;
    const auto id = row.id;
    if (!collapsed_groups_.erase(id)) collapsed_groups_.insert(id);
    update_visible_rows();
}
void TimelineView::refresh_snap_targets(const iiSharedCanvas::Document& doc)
{
    // Reuse the SDK's explicit timeline metadata limit as this projection's
    // memory budget; never retain stale boundaries after a failed rebuild.
    const auto budget=static_cast<std::size_t>(iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes);
    auto targets=project_timeline_snap_targets(doc,budget);
    if (targets) { snap_targets_=std::move(*targets); snap_error_.clear(); }
    else { snap_targets_.clear(); snap_error_=std::string(targets.error()); }
}
void TimelineView::refresh_document(const iiSharedCanvas::Document &doc,
                                    const std::string &selected)
{
    cancel_rename();
    if (!vm_->timeline->sequence.get().active && !drag_sequence_clip_.empty()) cancel_sequence_drag();
    rows_.clear();
    sequence_mode_=false;
    sequence_work_area_.reset();
#if CONGREGATION_LAYER_SLICE_API
    const auto sequence=vm_->timeline->sequence.get();
    if (sequence.active && doc.sequenceProject) {
        auto projected=project_sequence({*doc.sequenceProject,sequence.sequence_id,sequence.selected_clip_ids,
                                         sequence.show_through_edits,sequence.maximum_items});
        if (!projected) {snap_targets_.clear();snap_error_=projected.error();vm_->status.set(projected.error());update_visible_rows();return;}
        sequence_mode_=true;snap_targets_.clear();snap_error_.clear();
        const auto targets=project_sequence_snap_targets({*doc.sequenceProject,sequence.sequence_id,{},std::nullopt,
                                                          sequence.maximum_items});
        if (targets) snap_targets_=*targets;
        else {snap_error_=targets.error();vm_->status.set(targets.error());}
        if (projected->work_area && projected->time_base.denominator && projected->frame_rate.denominator) {
            const double factor=double(projected->time_base.numerator)*projected->frame_rate.numerator/
                (double(projected->time_base.denominator)*projected->frame_rate.denominator);
            const double first=double(projected->work_area->start-projected->start_ticks)*factor;
            const double last=first+double(projected->work_area->duration)*factor;
            if (std::isfinite(first) && std::isfinite(last) && first>=0 && last>first)
                sequence_work_area_=std::pair{first,last};
        }
        const auto append=[&](const auto& track) {
            if (track.kind==iiSharedCanvas::TimelineStreamKind::Subtitle &&
                !caption_track_visible(sequence.caption_visibility,track.id==sequence.active_caption_track_id)) return;
            auto& row=rows_.emplace_back();row.id=track.id;row.name=track.name;row.sequence=true;
            row.audio=track.kind==iiSharedCanvas::TimelineStreamKind::Audio;
            row.visible=track.enabled && !track.muted;
            row.mode=track.kind==iiSharedCanvas::TimelineStreamKind::Video ? "Video" :
                track.kind==iiSharedCanvas::TimelineStreamKind::Audio ? "Audio" :
                track.kind==iiSharedCanvas::TimelineStreamKind::Subtitle ? "Captions" : "Data";
            for (const auto& clip:track.clips) {
                row.sequence_clips.push_back({clip.id,clip.display_label,clip.first_frame,clip.end_frame,
                                              clip.enabled,clip.through_before,clip.through_after});
            }
            for (const auto& transition:track.transitions) {
                row.sequence_transitions.push_back({transition.id,transition.name,transition.first_frame,
                                                    transition.end_frame,transition.enabled,
                                                    transition.from_clip_id,transition.to_clip_id});
            }
        };
        if (sequence.first_track_is_bottom)
            for (auto it=projected->tracks.rbegin();it!=projected->tracks.rend();++it) append(*it);
        else for (const auto& track:projected->tracks) append(track);
        update_visible_rows();return;
    }
#endif
    refresh_snap_targets(doc);
    std::erase_if(collapsed_groups_, [&](const std::string& id) { return !doc.relations.groups.find(id); });
    selected_ = selected;
    selected_layers_ = selected.empty() ? std::vector<std::string>{} : std::vector<std::string>{selected};
    const auto frame = displayed_document_frame(vm_->timeline->frame(), doc.timeline.frameCount);
    for (const auto& projected : project_layer_group_rows(doc, {})) {
        auto& row = rows_.emplace_back();
        row.depth = projected.depth;
        row.parent = projected.parent_id;
        if (projected.group) {
            if (const auto* group = doc.relations.groups.find(projected.id)) update_group(row, *group);
        } else if (const auto* layer = iiSharedCanvas::findLayer(doc, projected.id)) {
            update_layer(row, doc, *layer, frame, false, true);
        }
    }
    for (auto it = doc.audioTracks.rbegin(); it != doc.audioTracks.rend(); ++it)
        rows_.push_back({it->id, it->name, "audio-track", "Audio", 1, !it->muted, {}, true});
    update_visible_rows();
}
// Filtering only projects row indexes. The document, layer visibility and
// cached previews stay owned by their existing models; restoring the filter
// returns to the prior unfiltered scroll position. Runs on the view thread.
void TimelineView::update_visible_rows()
{
    if (sequence_mode_) {
        visible_rows_.clear();visible_rows_.reserve(rows_.size());
        for (std::size_t i=0;i<rows_.size();++i) visible_rows_.push_back(i);
        auto options=ii::gui::ScrollOptions{.height=Metric::timelineBodyHeight,
            .virtual_content_height=std::max<double>(Metric::timelineBodyHeight,double(visible_rows_.size()*row_height))};
        owned_widgets::good(scroll_.set_scroll_options(options));
        owned_widgets::good(scroll_.set_scroll_offset(offset_));paint();return;
    }
    const bool isolated = vm_->isolated_layer_filter.get();
#if CONGREGATION_LAYER_NAME_FILTER
    const bool searching = vm_->layer_name_search_active.get();
#else
    const bool searching = false;
#endif
    const bool filtering = isolated || searching;
    if (filtering && !previous_filter_active_) unfiltered_offset_ = offset_;
    std::vector<LayerFilterRow> descriptors;
    descriptors.reserve(rows_.size());
    for (const auto& row : rows_) descriptors.push_back({row.id, row.audio});
#if CONGREGATION_LAYER_NAME_FILTER
    if (searching) {
        std::vector<LayerNameRow> names;
        names.reserve(rows_.size());
        for (const auto& row : rows_) names.push_back({row.id, row.name, row.audio});
        auto found = matching_layer_rows(names, vm_->layer_name_search_query.get());
        if (found) visible_rows_ = std::move(*found);
        else { visible_rows_.clear(); vm_->status.set(found.error()); }
    } else
#endif
        visible_rows_ = visible_layer_rows(descriptors, isolated, std::span<const std::string>(selected_layers_));
    if (filtering) {
        // Keep matching rows' ancestor context even when its disclosure is
        // closed; filtering never changes the saved disclosure state.
        std::unordered_map<std::string, std::size_t> group_rows;
        for (std::size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].group) group_rows.emplace(rows_[i].id, i);
        if (isolated && !vm_->selected_group.get().empty()) {
            const auto selected = group_rows.find(vm_->selected_group.get());
            if (selected != group_rows.end()) visible_rows_.push_back(selected->second);
        }
        if (isolated) for (const auto& id:vm_->selected_group_ids.get()) {
            const auto selected=group_rows.find(id);
            if (selected!=group_rows.end()) visible_rows_.push_back(selected->second);
        }
        std::vector<bool> keep(rows_.size(), false);
        for (auto index : visible_rows_) {
            if (index >= rows_.size()) continue;
            keep[index] = true;
            auto parent = rows_[index].parent;
            for (std::size_t steps = 0; !parent.empty() && steps < group_rows.size(); ++steps) {
                const auto found = group_rows.find(parent);
                if (found == group_rows.end()) break;
                keep[found->second] = true;
                parent = rows_[found->second].parent;
            }
        }
        visible_rows_.clear();
        for (std::size_t i = 0; i < keep.size(); ++i) if (keep[i]) visible_rows_.push_back(i);
    } else if (!collapsed_groups_.empty()) {
        std::unordered_map<std::string, bool> hidden_groups;
        std::vector<std::size_t> shown;
        shown.reserve(visible_rows_.size());
        for (auto index : visible_rows_) {
            const auto& row = rows_[index];
            const auto parent = hidden_groups.find(row.parent);
            const bool hidden = !row.parent.empty() &&
                (collapsed_groups_.contains(row.parent) || (parent != hidden_groups.end() && parent->second));
            if (row.group) hidden_groups[row.id] = hidden;
            if (!hidden) shown.push_back(index);
        }
        visible_rows_ = std::move(shown);
    }
    const auto next_offset = filtering ? 0. : previous_filter_active_ ? unfiltered_offset_ : offset_;
    previous_filter_active_ = filtering;
    drag_layer_.clear();
    auto options = ii::gui::ScrollOptions{.height = Metric::timelineBodyHeight,
        .virtual_content_height = std::max<double>(Metric::timelineBodyHeight,
                                                   double(visible_rows_.size() * row_height))};
    owned_widgets::good(scroll_.set_scroll_options(options));
    owned_widgets::good(scroll_.set_scroll_offset(next_offset));
    paint();
}
void TimelineView::apply_document_change(const iiSharedCanvas::Document &doc,
                                         const std::string &selected,
                                         const DocumentChange &change)
{
#if CONGREGATION_LAYER_SLICE_API
    if (sequence_mode_ || vm_->timeline->sequence.get().active) {refresh_document(doc,selected);return;}
#endif
    if (change.kind == DocumentChangeKind::reset) {
        refresh_document(doc, selected);
        return;
    }
    if (change.kind == DocumentChangeKind::selection) {
        select_layer(selected);
        return;
    }
    // Pure raster-tile edits cannot change timing. Retain the current target
    // projection for ordinary brush strokes; unknown or structural impacts
    // are rebuilt conservatively so new keyframes never leave stale targets.
    const bool pure_pixels=change.kind==DocumentChangeKind::pixels && !change.timing && change.impact &&
        !change.impact->header && change.impact->layers.empty() && change.impact->assets.empty() &&
        change.impact->audioTracks.empty() && !change.impact->pixels.empty();
    if (!pure_pixels && change.kind!=DocumentChangeKind::name) refresh_snap_targets(doc);
    const auto frame = displayed_document_frame(vm_->timeline->frame(), doc.timeline.frameCount);
    std::vector<std::size_t> dirty;
    if (selected_ != selected) cancel_rename();
    const auto old_selected = selected_;
    selected_ = selected;
    const auto scope = change.impact;
    const auto contains = [](const auto& ids, const std::string& id) {
        return std::ranges::find(ids, id) != ids.end();
    };
    const auto pixels_changed = [&](const Row& row) {
        return scope && row.preview_key && (contains(scope->assets, row.preview_key->asset) ||
            std::ranges::find(scope->pixels, row.preview_key->asset, &iiSharedCanvas::IiscRasterChange::asset) != scope->pixels.end());
    };
    if (change.kind == DocumentChangeKind::structure) {
        const auto previous = rows_;
        std::erase_if(collapsed_groups_, [&](const std::string& id) { return !doc.relations.groups.find(id); });
        const bool grouped = !doc.relations.groups.groups().empty() ||
            std::ranges::any_of(previous, [](const Row& row) { return row.group; });
        std::unordered_map<std::string, Row> retained;
        retained.reserve(rows_.size());
        for (auto &row : rows_) retained.emplace(row.id, std::move(row));
        rows_.clear(); rows_.reserve(doc.layers.size() + doc.audioTracks.size() + doc.relations.groups.groups().size());
        for (const auto& projected : project_layer_group_rows(doc, {})) {
            const auto& id = projected.id;
            auto old = retained.find(id);
            const bool added = old == retained.end() || old->second.audio || old->second.group != projected.group;
            Row row = added ? Row{} : std::move(old->second);
            row.depth = projected.depth;
            row.parent = projected.parent_id;
            if (projected.group) {
                if (const auto* group = doc.relations.groups.find(id)) update_group(row, *group);
            } else if (const auto* layer = iiSharedCanvas::findLayer(doc, id)) {
                const bool modified = added || !scope || contains(scope->layers, id) ||
                    (change.timing && std::holds_alternative<iiSharedCanvas::VideoLayer>(*layer));
                const bool pixels = pixels_changed(row);
                if (modified || pixels) update_layer(row, doc, *layer, frame, pixels, modified);
            }
            rows_.push_back(std::move(row));
        }
        for (auto it = doc.audioTracks.rbegin(); it != doc.audioTracks.rend(); ++it) {
            auto old = retained.find(it->id);
            if (old != retained.end() && old->second.audio && scope && !contains(scope->audioTracks, it->id))
                rows_.push_back(std::move(old->second));
            else
                rows_.push_back(Row{it->id, it->name, "audio-track", "Audio", 1, !it->muted, {}, true});
        }
        if (previous.size() != rows_.size()) {
            auto options = ii::gui::ScrollOptions{.height = Metric::timelineBodyHeight,
                .virtual_content_height = std::max<double>(Metric::timelineBodyHeight,
                                                             double(rows_.size() * row_height))};
            owned_widgets::good(scroll_.set_scroll_options(options));
        }
        for (std::size_t i = 0; i < std::max(previous.size(), rows_.size()); ++i)
            if (i >= previous.size() || i >= rows_.size() || previous[i] != rows_[i]) dirty.push_back(i);
        if (grouped) { update_visible_rows(); return; }
        if (!vm_->isolated_layer_filter.get() && !vm_->layer_name_search_active.get()) {
            visible_rows_.clear(); visible_rows_.reserve(rows_.size());
            for (std::size_t i = 0; i < rows_.size(); ++i) visible_rows_.push_back(i);
        }
    } else {
        // An unknown asset must conservatively invalidate all matching content.
        std::string asset = change.asset;
        if (change.kind == DocumentChangeKind::pixels && asset.empty() && !change.layer.empty()) {
            const auto* item = iiSharedCanvas::findLayer(doc, change.layer);
            if (item) if (const auto* value = iiSharedCanvas::resolveAssetAt(doc, *item, change.frame))
                asset = iiSharedCanvas::assetId(*value);
        }
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            auto &row = rows_[index];
            if (row.group) {
                if (const auto* group = doc.relations.groups.find(row.id)) {
                    const auto previous = row;
                    update_group(row, *group);
                    if (row != previous) dirty.push_back(index);
                }
                continue;
            }
            if (row.audio) {
                if ((change.kind == DocumentChangeKind::name || change.kind == DocumentChangeKind::properties) &&
                    (change.layer.empty() || change.layer == row.id)) {
                    if (const auto* track = iiSharedCanvas::findAudioTrack(doc, row.id)) {
                        if (row.name != track->name || row.visible == track->muted) dirty.push_back(index);
                        row.name = track->name; row.visible = !track->muted;
                    }
                }
                continue;
            }
            const bool targeted = change.layer.empty() || row.id == change.layer;
            const bool shared = !asset.empty() && row.preview_key && row.preview_key->asset == asset;
            const auto* item = iiSharedCanvas::findLayer(doc, row.id);
            if (!item) continue;
            const bool check = scope
                ? (contains(scope->layers, row.id) || pixels_changed(row) ||
                   (change.timing && std::holds_alternative<iiSharedCanvas::VideoLayer>(*item)))
                : change.kind == DocumentChangeKind::frames ||
                ((change.kind == DocumentChangeKind::name || change.kind == DocumentChangeKind::properties) && targeted) ||
                (change.kind == DocumentChangeKind::pixels && (targeted || shared || (change.layer.empty() && asset.empty())));
            if (!check) continue;
            {
                const auto previous = row;
                const auto current = layer_preview_key(doc, *item, frame);
                const bool force = scope ? pixels_changed(row) : change.kind == DocumentChangeKind::pixels &&
                    ((asset.empty() && targeted) || (current && current->asset == asset));
                update_layer(row, doc, *item, frame, force, scope ? contains(scope->layers, row.id) :
                             change.kind == DocumentChangeKind::frames ||
                             (change.kind == DocumentChangeKind::pixels && targeted));
                if (previous != row) dirty.push_back(index);
            }
        }
    }
    if ((vm_->isolated_layer_filter.get() &&
         (change.kind == DocumentChangeKind::structure || old_selected != selected_)) ||
        (vm_->layer_name_search_active.get() &&
         (change.kind == DocumentChangeKind::structure || change.kind == DocumentChangeKind::name))) {
        update_visible_rows();
        return;
    }
    if (old_selected != selected_) {
        for (std::size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].id == old_selected || rows_[i].id == selected_) dirty.push_back(i);
    }
    std::ranges::sort(dirty);
    dirty.erase(std::unique(dirty.begin(), dirty.end()), dirty.end());
    paint_rows(dirty);
}
void TimelineView::refresh_frame(const iiSharedCanvas::Document &doc, int requested)
{
    if (sequence_mode_) {paint();return;}
    const auto frame = displayed_document_frame(requested, doc.timeline.frameCount);
    std::vector<std::size_t> dirty;
    if (!doc.relations.groups.groups().empty()) {
        // Group rows interrupt flat layer indexes. Match retained previews by
        // stable identity so a frame change never treats a folder as content.
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            auto& row = rows_[index];
            if (row.group || row.audio) continue;
            const auto* layer = iiSharedCanvas::findLayer(doc, row.id);
            if (!layer) { refresh_document(doc, selected_); return; }
            const auto key = layer_preview_key(doc, *layer, frame);
            if (key == row.preview_key) continue;
            row.preview_key = key;
            row.preview = key ? render_layer_preview(doc, *layer, frame) : nullptr;
            dirty.push_back(index);
        }
        paint_rows(dirty);
        return;
    }
    std::size_t i = 0;
    for (auto layer = doc.layers.rbegin(); layer != doc.layers.rend(); ++layer, ++i) {
        // Document rows follow the same top-to-bottom order. If a caller
        // missed a structural change, recover rather than using stale rows.
        if (i >= rows_.size() || rows_[i].audio ||
            rows_[i].id != iiSharedCanvas::layerProperties(*layer).id) {
            continue;
        }
        auto &row = rows_[i];
        const auto key = layer_preview_key(doc, *layer, frame);
        if (key == row.preview_key) continue;
        row.preview_key = key;
        row.preview = key ? render_layer_preview(doc, *layer, frame) : nullptr;
        dirty.push_back(i);
    }
    if (i < rows_.size() && !rows_[i].audio) { refresh_document(doc, selected_); return; }
    paint_rows(dirty);
}
void TimelineView::select_layer(const std::string &selected)
{
    select_layers(selected, selected.empty() ? std::vector<std::string>{} : std::vector<std::string>{selected});
}
void TimelineView::select_layers(const std::string& selected, std::vector<std::string> ids)
{
    if (selected_ == selected && selected_layers_ == ids) return;
    const auto next_active = selected;
    cancel_rename();
    const auto old = std::move(selected_layers_);
    const auto old_active = std::move(selected_);
    selected_ = next_active; selected_layers_ = std::move(ids);
    if (vm_->isolated_layer_filter.get()) { update_visible_rows(); return; }
    std::vector<std::size_t> dirty;
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].id == old_active || rows_[i].id == selected_ ||
            std::ranges::find(old, rows_[i].id) != old.end() ||
            std::ranges::find(selected_layers_, rows_[i].id) != selected_layers_.end()) dirty.push_back(i);
    paint_rows(dirty);
}
void TimelineView::paint(bool update_rows)
{
    using namespace owned_widgets;
    const auto rs = ruler_.snapshot(), bs = body_.snapshot();
    if (!rs || !bs)
        return;
    const auto state = vm_->timeline->state.get();
    row_timing_ = std::pair{state.rate, state.duration};
    const double width = rs->bounds.width;
    const TimelineGrid grid(state, width, vm_->timeline->zoom.get());
    const auto blue = Color::blue;
    ii::gui::WidgetDrawing header;
    image(header, {0, Metric::size22, lvui::design_icon_default_extent,
                   lvui::design_icon_default_extent}, "inspectionsEye");
    text(header, {Metric::space24, Metric::space16, Metric::size185, Metric::size22},
         "Layer / Track", Metric::textDescription, Metric::weightMedium);
    image(header, {Metric::size216, Metric::size22, lvui::design_icon_default_extent,
                   lvui::design_icon_default_extent}, "layer-mask");
    image(header, {Metric::size240, Metric::size22, lvui::design_icon_default_extent,
                   lvui::design_icon_default_extent}, "lock");
    text(header, {Metric::size264, Metric::space16, Metric::size90, Metric::size22}, "Mode");
    text(header, {Metric::size360, Metric::space16, Metric::size56, Metric::size22}, "Opacity");
    const auto step = grid.stride(grid.visible_frames);
    const int label_interval = int(std::ceil((Metric::size44 + Metric::space8) / (grid.frame_width * step)));
    for (std::int64_t frame = 0; frame <= grid.visible_frames; frame += step)
    {
        const auto x = grid.x(frame);
        const bool major = (frame / step) % label_interval == 0;
        line(header,
             {float(x), float(major ? Metric::size18 : Metric::size26),
              Metric::stroke1, float(major ? Metric::size26 : Metric::space10)},
             Color::textCaption);
        if (major && x + Metric::size44 <= width) {
            const auto seconds = std::round(1000. * frame / grid.rate) / 1000.;
            text(header, {float(x), 0, Metric::size44, Metric::size18}, ii::core::format_decimal(seconds) + "s");
        }
    }
    if (sequence_mode_ && sequence_work_area_) {
        const auto first=std::clamp(sequence_work_area_->first,0.,grid.visible_frames);
        const auto last=std::clamp(sequence_work_area_->second,0.,grid.visible_frames);
        if (last>first)
            line(header,{float(grid.x(first)),Metric::size44-Metric::space4,
                         float(grid.x(last)-grid.x(first)),Metric::space4},Color::blue);
    }
    const auto play_x = grid.x(state.frame);
    header.images.push_back(
        {{float(play_x - Metric::size22 / 2.0), Metric::size18, Metric::size22, Metric::size26},
         marker_});
    good(ruler_.set_drawing(std::move(header)));
    if (update_rows) {
        std::vector<bool> visible(row_slots_.size(), false);
        for (std::size_t i = 0; i < visible_rows_.size(); ++i) {
            const auto y = double(i) * row_height - offset_;
            if (y + row_height <= 0 || y >= bs->bounds.height) continue;
            visible[i % row_slots_.size()] = true;
            paint_row(i);
        }
        for (std::size_t slot = 0; slot < row_slots_.size(); ++slot) {
            if (!visible[slot]) {
                good(row_slots_[slot].set_visible(false));
                slot_rows_[slot] = std::numeric_limits<std::size_t>::max();
            }
        }
    }
    good(playhead_.set_frame({float(play_x - Metric::stroke1), 0, Metric::space2, bs->bounds.height}));
    ii::gui::WidgetDrawing playhead;
    line(playhead, {0, 0, Metric::space2, bs->bounds.height}, blue);
    good(playhead_.set_drawing(std::move(playhead)));
}
void TimelineView::paint_rows(const std::vector<std::size_t> &changed)
{
    for (const auto index : changed) {
        if (!vm_->isolated_layer_filter.get() && !vm_->layer_name_search_active.get() && collapsed_groups_.empty()) {
            paint_row(index); continue;
        }
        const auto found = std::ranges::find(visible_rows_, index);
        if (found != visible_rows_.end()) paint_row(std::size_t(found - visible_rows_.begin()));
    }
}
void TimelineView::paint_row(std::size_t i)
{
    using namespace owned_widgets;
    if (row_slots_.empty()) return;
    const auto slot = i % row_slots_.size();
    if (i >= visible_rows_.size()) {
        if (slot_rows_[slot] == i) {
            good(row_slots_[slot].set_visible(false));
            slot_rows_[slot] = std::numeric_limits<std::size_t>::max();
        }
        return;
    }
    const auto source_index = visible_rows_[i];
    if (source_index >= rows_.size()) return;
    const auto rs = ruler_.snapshot(), bs = body_.snapshot();
    if (!rs || !bs) return;
    const auto position = double(i) * row_height - offset_;
    if (position + row_height <= 0 || position >= bs->bounds.height) return;
    const auto state = vm_->timeline->state.get();
    const TimelineGrid grid(state, rs->bounds.width, vm_->timeline->zoom.get());
    const auto document_frames = std::round(state.duration * grid.rate);
    const double y = 0;
    good(row_slots_[slot].set_frame({0, float(position), bs->bounds.width, float(row_height)}));
    good(row_slots_[slot].set_visible(true));
    slot_rows_[slot] = source_index;
    ii::gui::WidgetDrawing body;
    const auto &r = rows_[source_index];
    if (r.sequence) {
        good(row_masks_[slot].set_visible(false));
        good(row_expand_open_[slot].set_visible(false));good(row_expand_closed_[slot].set_visible(false));
        const auto state=vm_->timeline->sequence.get();
        const bool targeted=std::ranges::find(state.target_track_ids,r.id)!=state.target_track_ids.end();
        if (targeted) line(body,{Metric::space24,float(y),Metric::size190,Metric::size22},Color::blueOverlay);
        text(body,{Metric::size32,float(y+body_text_inset),Metric::size180,Metric::textBodyLineHeight},
             r.name.empty() ? r.mode : r.name,Metric::textBody,Metric::weightMedium);
        text(body,{Metric::size272,float(y+body_text_inset),Metric::size84,Metric::textBodyLineHeight},r.mode);
        const auto selected_clip=[&](const std::string& id) {
            return std::ranges::find(state.selected_clip_ids,id)!=state.selected_clip_ids.end();
        };
        const auto destination=[&](const std::string& source) -> std::string_view {
            if (sequence_drag_started_ && sequence_drag_preview_)
                for (const auto& [from,to]:sequence_drag_preview_->track_destinations)
                    if (from==source) return to;
            return source;
        };
        const auto paint_clip=[&](const auto& clip,bool selected) {
            const auto displacement=selected && sequence_drag_started_ && sequence_drag_preview_ ?
                sequence_drag_preview_->delta_frames : 0.;
            const auto first=std::max(0.,clip.first_frame+displacement),last=std::min(grid.visible_frames,clip.end_frame+displacement);
            if (!(last>first)) return;
            const auto left=grid.x(first),right=grid.x(last);
            line(body,{float(left),float(y),float(right-left),Metric::size20},
                 selected ? Color::blueOverlay : Color::surfaceControl);
            if (right-left>Metric::size30)
                text(body,{float(left+Metric::space4),float(y+body_text_inset),float(right-left-Metric::space4),
                           Metric::textBodyLineHeight},clip.name,Metric::textBody);
            if (state.show_through_edits && clip.through_before)
                line(body,{float(left),float(y),Metric::stroke1,Metric::size20},Color::blue);
            if (state.show_through_edits && clip.through_after)
                line(body,{float(right-Metric::stroke1),float(y),Metric::stroke1,Metric::size20},Color::blue);
        };
        for (const auto& clip:r.sequence_clips) {
            const auto selected=selected_clip(clip.id);
            if (!selected || destination(r.id)==r.id) paint_clip(clip,selected);
        }
        if (sequence_drag_started_ && sequence_drag_preview_)
            for (const auto& source:rows_) if (source.sequence && source.id!=r.id && destination(source.id)==r.id)
                for (const auto& clip:source.sequence_clips) if (selected_clip(clip.id)) paint_clip(clip,true);
        const auto transition_selected=[&](const auto& transition) {
            return (!transition.from_clip_id.empty() && selected_clip(transition.from_clip_id)) ||
                   (!transition.to_clip_id.empty() && selected_clip(transition.to_clip_id));
        };
        const auto paint_transition=[&](const auto& transition) {
            const bool moves=sequence_drag_started_ && sequence_drag_preview_ &&
                transition_selected(transition);
            const auto displacement=moves ? sequence_drag_preview_->delta_frames : 0.;
            const auto first=std::max(0.,transition.first_frame+displacement),last=std::min(grid.visible_frames,transition.end_frame+displacement);
            if (!(last>first)) return;
            const auto left=grid.x(first),right=grid.x(last);
            line(body,{float(left),float(y+Metric::size20-Metric::stroke1),float(right-left),Metric::stroke1},
                 transition.enabled ? Color::blue : Color::surfaceControl);
            line(body,{float(left),float(y),Metric::stroke1,Metric::size20},Color::blue);
            line(body,{float(right-Metric::stroke1),float(y),Metric::stroke1,Metric::size20},Color::blue);
        };
        for (const auto& transition:r.sequence_transitions) {
            if (!transition_selected(transition) || destination(r.id)==r.id) paint_transition(transition);
        }
        if (sequence_drag_started_ && sequence_drag_preview_)
            for (const auto& source:rows_) if (source.sequence && source.id!=r.id && destination(source.id)==r.id)
                for (const auto& transition:source.sequence_transitions)
                    if (transition_selected(transition)) paint_transition(transition);
        if (sequence_drag_started_ && sequence_drag_preview_ && sequence_drag_preview_->snapped_frame &&
            *sequence_drag_preview_->snapped_frame>=0 && *sequence_drag_preview_->snapped_frame<=grid.visible_frames)
            line(body,{float(grid.x(*sequence_drag_preview_->snapped_frame)),float(y),Metric::stroke1,Metric::size20},Color::blue);
        good(row_slots_[slot].set_drawing(std::move(body)));return;
    }
    good(row_masks_[slot].set_visible(r.has_mask || r.has_group_mask));
    const auto indentation = std::min(double(r.depth) * Metric::space12, double(Metric::size100));
    const auto disclosure_x = Metric::space24 + indentation;
    const bool closed = r.group && collapsed_groups_.contains(r.id);
    for (auto control : {row_expand_open_[slot], row_expand_closed_[slot]}) {
        good(control.set_frame({float(disclosure_x), 0, float(row_height), float(row_height)}));
        if (r.group) good(control.set_accessibility_name((closed ? "Expand " : "Collapse ") + r.name));
    }
    good(row_expand_open_[slot].set_visible(r.group && !closed));
    good(row_expand_closed_[slot].set_visible(r.group && closed));
    if ((r.group && (vm_->selected_group.get() == r.id ||
                     std::ranges::find(vm_->selected_group_ids.get(),r.id)!=vm_->selected_group_ids.get().end())) ||
        std::ranges::find(selected_layers_, r.id) != selected_layers_.end() || (r.audio && r.id == selected_)) {
        if ((r.id == selected_ || (r.group && r.id==vm_->selected_group.get())) &&
            vm_->layer_mask_editing.get() && (r.has_mask || r.has_group_mask))
            line(body, {Metric::size216, float(y), Metric::size22, Metric::size22}, Color::blueOverlay);
        else
            line(body, {Metric::space24, float(y), Metric::size190, Metric::size22}, Color::blueOverlay);
    }
    image(body, {0, float(y + Metric::space2), lvui::design_icon_default_extent,
                 lvui::design_icon_default_extent}, r.visible ? "inspectionsEye" : "lock");
    const Rect preview_bounds{float(r.group ? disclosure_x + row_height : Metric::size32 + indentation),
                              float(y + Metric::space2),
                              lvui::design_icon_default_extent, lvui::design_icon_default_extent};
    if (r.group) image(body, preview_bounds, "nodesfolder");
    else if (r.audio) image(body, preview_bounds, r.icon);
    else {
        const auto background = editor::linear(Color::surfaceControl);
        body.panels.push_back({preview_bounds, background, background});
        if (r.preview) body.images.push_back({preview_bounds, r.preview});
    }
    if (r.has_group_vector_mask)
        image(body, {Metric::size240, float(y + Metric::space2), lvui::design_icon_default_extent,
                     lvui::design_icon_default_extent}, "pen");
    const auto label_x = r.group ? disclosure_x + row_height * 2 : Metric::size52 + indentation;
    text(body, {float(label_x), float(y + body_text_inset), float(std::max(0., Metric::size216 - Metric::space4 - label_x)),
                Metric::textBodyLineHeight}, r.name, Metric::textBody, Metric::weightMedium);
    const auto control = editor::linear(Color::surfaceControl);
    body.panels.push_back({{Metric::size264, float(y + Metric::stroke1), Metric::size94, Metric::size20},
                           control, control, Metric::radius6});
    if (!r.audio && !r.group)
        body.panels.push_back({{Metric::size360, float(y + Metric::stroke1), Metric::size56, Metric::size20},
                               control, control, Metric::radius6});
    text(body, {Metric::size272, float(y + body_text_inset), Metric::size84, Metric::textBodyLineHeight},
         r.mode, Metric::textBody, Metric::weightMedium);
    if (!r.audio && !r.group)
        text(body, {Metric::size366, float(y + body_text_inset), Metric::size48, Metric::textBodyLineHeight},
             ii::core::format_decimal(std::round(r.opacity * 100)) + "%", Metric::textBody,
             Metric::weightMedium);
    if (r.content_frames) {
        const double first = r.content_frames->firstFrame;
        const auto one_past_last = double(r.content_frames->lastFrame) + 1;
        const auto end = std::min({one_past_last, document_frames, grid.visible_frames});
        if (first < end)
            line(body, {float(grid.x(first)), float(y), float(grid.x(end) - grid.x(first)), Metric::size20},
                 Color::surfaceControl);
    }
    constexpr double audio_divisions_per_second = 4;
    const auto division = r.audio ? grid.rate / audio_divisions_per_second : 1.;
    const auto visible_divisions = grid.visible_frames / division;
    const auto step = grid.stride(visible_divisions);
    for (std::int64_t i = 0; i < visible_divisions; i += step) {
        const auto x = grid.x(i * division);
        const auto w = grid.x(std::min(grid.visible_frames, (i + step) * division)) - x;
        line(body, {float(x + Metric::stroke1), float(y + Metric::size20),
                    float(std::max(0., w - Metric::space2)), Metric::stroke1});
        if ((i / step) % 4 == 0 && (r.audio || i < document_frames))
            text(body, {float(x + Metric::size3), float(y + Metric::space6), Metric::size30,
                        Metric::space12},
                 r.audio ? ii::core::format_decimal(i / audio_divisions_per_second) + "s"
                         : std::to_string(i + 1));
    }
    for (int key : r.keys) {
        if (key >= grid.visible_frames) continue;
        const auto x = grid.x(key + .5);
        constexpr auto icon_extent = lvui::design_icon_default_extent;
        image(body, {float(x - icon_extent / 2), float(y + (row_height - icon_extent) / 2),
                     icon_extent, icon_extent}, "keyframe");
    }
    good(row_slots_[slot].set_drawing(std::move(body)));
}
void TimelineView::cancel_sequence_drag()
{
    const bool repaint=sequence_drag_started_ || sequence_drag_preview_.has_value();
    if (sequence_drag_started_ && vm_->sequence_move_cancel) vm_->sequence_move_cancel();
    if (!drag_sequence_clip_.empty()) (void)body_.set_escape_action({});
    drag_sequence_track_.clear();drag_sequence_clip_.clear();sequence_drag_started_=false;
    sequence_drag_deferred_selection_=false;sequence_drag_preview_.reset();
    if (repaint) paint();
}

ii::core::Result<bool> TimelineView::input(const ii::gui::WidgetInput &e, bool ruler)
{
    using namespace owned_widgets;
    using K = ii::gui::WidgetInputKind;
    auto widget = ruler ? ruler_ : body_;
    auto bounds = take(widget.snapshot()).bounds;
    // A timeline can be mounted inside an LVUI content host. In that case
    // the event's logical coordinates and the snapshot's window coordinates
    // do not share an origin; iiGUI supplies the target-local position.
    const auto x = e.local_position ? e.local_position->x : e.x - bounds.x;
    const auto y = e.local_position ? e.local_position->y : e.y - bounds.y;
    if (e.kind == K::focus_lost || e.kind == K::pointer_cancel)
    {
        dragging_ = false;
        drag_layer_.clear();
        cancel_sequence_drag();
        return false;
    }
    if (e.kind==K::key_down && e.key==ii::gui::WidgetKey::escape && !drag_sequence_clip_.empty()) {
        cancel_sequence_drag();return true;
    }
    if (e.kind == K::key_down && e.key == ii::gui::WidgetKey::enter && !ruler)
    {
        // Sequence Enter belongs to its render command, not the canvas-layer
        // rename interaction; let the window-level shortcut router handle it.
        if (sequence_mode_) return false;
        begin_rename();
        return true;
    }
    if (e.kind == K::key_down)
    {
        if (e.key==ii::gui::WidgetKey::character && e.text=="s" && !e.shift && !e.control &&
            !e.meta && !e.alt && !e.text_input_active) {
            vm_->timeline->snap_enabled.set(!vm_->timeline->snap_enabled.get());
            return true;
        }
        if (e.key == ii::gui::WidgetKey::left || e.key == ii::gui::WidgetKey::right)
        {
            if (sequence_mode_) vm_->timeline->playing(false);
            vm_->timeline->advance(e.key == ii::gui::WidgetKey::left ? -1 : 1);
            return true;
        }
        if (e.key == ii::gui::WidgetKey::space)
        {
            vm_->timeline->playing(!vm_->timeline->state.get().playing);
            good(body_.request_frames());
            return true;
        }
    }
    if (e.kind == K::pointer_down)
    {
        if (!drag_sequence_clip_.empty()) cancel_sequence_drag();
        good(widget.focus());
        if (sequence_mode_ && !ruler) {
            const auto index=std::size_t(std::max(0.,std::floor((y+offset_)/row_height)));
            if (index>=visible_rows_.size() || visible_rows_[index]>=rows_.size()) return true;
            const auto& row=rows_[visible_rows_[index]];
            if (x<columns) {
                if (vm_->sequence_track_target_requested)
                    vm_->sequence_track_target_requested(row.id,e.shift || e.control || e.meta);
                return true;
            }
            const auto ruler_bounds=take(ruler_.snapshot()).bounds;
            const auto timing=vm_->timeline->state.get();
            const TimelineGrid grid(timing,ruler_bounds.width,vm_->timeline->zoom.get());
            const auto frame=grid.time_at(x + bounds.x - ruler_bounds.x)*grid.rate;
            const auto clip=std::find_if(row.sequence_clips.rbegin(),row.sequence_clips.rend(),[&](const auto& value) {
                return frame>=value.first_frame && frame<value.end_frame;
            });
            const auto clip_id=clip==row.sequence_clips.rend() ? std::string{} : clip->id;
            const bool additive=e.shift || e.control || e.meta;
            const auto selected=vm_->timeline->sequence.get().selected_clip_ids;
            const bool already_selected=!clip_id.empty() && std::ranges::find(selected,clip_id)!=selected.end();
            const bool can_drag=vm_->sequence_move_begin && vm_->sequence_move_preview &&
                                vm_->sequence_move_commit && vm_->sequence_move_cancel;
            // Keep an existing multi-selection during a possible drag. A
            // click without movement still performs the ordinary selection.
            if (vm_->sequence_clip_selection_requested && (additive || !already_selected || !can_drag))
                vm_->sequence_clip_selection_requested(row.id,clip_id,additive);
            if (!additive && !clip_id.empty() && can_drag) {
                drag_sequence_track_=row.id;drag_sequence_clip_=clip_id;drag_sequence_x_=e.x;drag_sequence_y_=e.y;
                sequence_drag_deferred_selection_=already_selected;
                // Embedded hosts route Escape through an explicit action.
                // Install it only while a drag is pending so ordinary Escape
                // handling elsewhere in the window remains available.
                const auto weak=weak_from_this();
                good(body_.set_escape_action([weak] {if (auto view=weak.lock()) view->cancel_sequence_drag();}));
            }
            return true;
        }
        if (x >= columns)
        {
            if (sequence_mode_ && ruler && e.alt) {
                vm_->status.set("Sequence timing is configured in Sequence Settings");return true;
            }
            if (sequence_mode_) vm_->timeline->playing(false);
            dragging_ = true;
            rate_drag_ = ruler && e.alt;
            down_y_ = e.y;
            down_rate_ = int(std::lround(vm_->timeline->state.get().rate));
        }
        else if (!ruler)
        {
            const auto index =
                std::size_t(std::max(0., std::floor((y + offset_) / row_height)));
            if (index >= visible_rows_.size() || visible_rows_[index] >= rows_.size())
                return false;
            const auto row = rows_[visible_rows_[index]];
            if (row.group) {
                const auto disclosure_x = Metric::space24 +
                    std::min(double(row.depth) * Metric::space12, double(Metric::size100));
                if (x < Metric::size22) {
                    if (vm_->group_visibility_requested) vm_->group_visibility_requested(row.id, !row.visible);
                } else if (row.has_group_mask && x>=Metric::size216 && x<Metric::size240) {
                    vm_->select_layer_mask(row.id);
                } else if (x >= disclosure_x && x < disclosure_x + row_height) {
                    toggle_group(index % row_slots_.size());
                } else if (x < Metric::size264 && (vm_->group_node_selection_requested || vm_->group_selection_requested)) {
                    std::vector<std::string> visible;
                    visible.reserve(visible_rows_.size());
                    for (const auto candidate:visible_rows_)
                        if (candidate<rows_.size() && !rows_[candidate].audio) visible.push_back(rows_[candidate].id);
                    if (vm_->group_node_selection_requested)
                        vm_->group_node_selection_requested(row.id,e.shift,e.control || e.meta,std::move(visible));
                    else vm_->group_selection_requested(row.id);
                }
                return true;
            }
            if (x < Metric::size22)
                vm_->check_layer(row.id, !row.visible);
            else if (row.has_mask && x >= Metric::size216 && x < Metric::size240)
                vm_->select_layer_mask(row.id);
            else if (row.audio && x >= Metric::size264)
                return true;
            else if (x >= Metric::size360)
            {
                if (auto callback = vm_->layer_opacity_changed)
                    callback(row.id, row.opacity <= .1 ? 1 : row.opacity - .1);
            }
            else if (x >= Metric::size264)
            {
                if (auto callback = vm_->layer_mode_changed)
                    callback(row.id);
            }
            else
            {
                if (!row.audio && !e.shift && !e.control && !e.meta &&
                    !vm_->isolated_layer_filter.get() && !vm_->layer_name_search_active.get()) drag_layer_ = row.id;
                drag_start_y_ = e.y;
                if (!row.audio && vm_->layer_selection_requested) {
                    std::vector<std::string> visible;
                    visible.reserve(visible_rows_.size());
                    for (const auto index : visible_rows_)
                        if (index < rows_.size() && !rows_[index].audio)
                            visible.push_back(rows_[index].id);
                    vm_->layer_selection_requested(row.id, e.shift, e.control || e.meta, std::move(visible));
                } else vm_->select_layer(row.id);
            }
            return true;
        }
    }
    if (!drag_sequence_clip_.empty() && !ruler && (e.kind==K::pointer_move || e.kind==K::pointer_up)) {
        const auto index=std::size_t(std::max(0.,std::floor((y+offset_)/row_height)));
        const bool valid_row=y>=0 && y<bounds.height && x>=columns && index<visible_rows_.size() &&
                             visible_rows_[index]<rows_.size();
        const auto target=valid_row ? rows_[visible_rows_[index]].id : std::string{};
        const bool same_row=valid_row && target==drag_sequence_track_;
        if (!sequence_drag_started_ && (std::abs(e.x-drag_sequence_x_)>=Metric::space4 ||
                                       std::abs(e.y-drag_sequence_y_)>=Metric::space4)) {
            const auto selected=vm_->timeline->sequence.get().selected_clip_ids;
            if (std::ranges::find(selected,drag_sequence_clip_)==selected.end() ||
                !vm_->sequence_move_begin || !vm_->sequence_move_begin()) {
                cancel_sequence_drag();return true;
            }
            sequence_drag_started_=true;
        }
        if (sequence_drag_started_) {
            const auto ruler_bounds=take(ruler_.snapshot()).bounds;
            const TimelineGrid grid(vm_->timeline->state.get(),ruler_bounds.width,vm_->timeline->zoom.get());
            const auto delta=(e.x-drag_sequence_x_)/grid.frame_width;
            if (same_row && vm_->sequence_move_preview)
                sequence_drag_preview_=vm_->sequence_move_preview(delta,grid.frame_width,Metric::space8);
            else if (valid_row && vm_->sequence_track_move_preview && vm_->sequence_track_move_commit)
                sequence_drag_preview_=vm_->sequence_track_move_preview(delta,grid.frame_width,Metric::space8,
                                                                        drag_sequence_track_,target);
            else sequence_drag_preview_.reset();
            if (e.kind==K::pointer_up) {
                if (!valid_row || (!same_row && (!vm_->sequence_track_move_preview || !vm_->sequence_track_move_commit))) {
                    cancel_sequence_drag();vm_->status.set("The destination sequence track is unavailable");return true;
                }
                const auto source=drag_sequence_track_;
                // Clear presentation before the owner publishes a document
                // change, which can synchronously rebuild these retained rows.
                drag_sequence_track_.clear();drag_sequence_clip_.clear();sequence_drag_started_=false;
                sequence_drag_deferred_selection_=false;sequence_drag_preview_.reset();
                (void)body_.set_escape_action({});paint();
                if (same_row && vm_->sequence_move_commit)
                    vm_->sequence_move_commit(delta,grid.frame_width,Metric::space8);
                else if (vm_->sequence_track_move_commit)
                    vm_->sequence_track_move_commit(delta,grid.frame_width,Metric::space8,source,target);
            } else paint();
            return true;
        }
        if (e.kind==K::pointer_up) {
            const auto track=std::move(drag_sequence_track_),clip=std::move(drag_sequence_clip_);
            drag_sequence_track_.clear();drag_sequence_clip_.clear();
            (void)body_.set_escape_action({});
            const auto select=sequence_drag_deferred_selection_;
            sequence_drag_deferred_selection_=false;
            if (select && vm_->sequence_clip_selection_requested)
                vm_->sequence_clip_selection_requested(track,clip,false);
        }
        return true;
    }
    if (!drag_layer_.empty() && e.kind == K::pointer_up)
    {
        auto key = std::exchange(drag_layer_, {});
        if (std::abs(e.y - drag_start_y_) < Metric::space4) return true;
        const auto position=std::size_t(std::max(0.,std::floor((y+offset_)/row_height)));
        if (position<visible_rows_.size() && visible_rows_[position]<rows_.size() &&
            rows_[visible_rows_[position]].group) {
            vm_->move_layer(std::move(key),rows_[visible_rows_[position]].id,"");
        } else if (std::ranges::none_of(rows_, [](const Row& value) { return value.group; })) {
            const auto from=std::ranges::find(rows_,key,&Row::id);
            auto target=std::min(position,rows_.size());
            if (from!=rows_.end() && target<rows_.size() && std::size_t(from-rows_.begin())<target) ++target;
            vm_->move_layer(std::move(key),"",target<rows_.size() ? rows_[target].id : "");
        }
        return true;
    }
    if (dragging_ &&
        (e.kind == K::pointer_down || e.kind == K::pointer_move || e.kind == K::pointer_up))
    {
        if (rate_drag_)
        {
            const auto rate =
                std::clamp(down_rate_ + int(std::round((down_y_ - e.y) / Metric::space4)), 1, 240);
            vm_->timeline->set_rate(rate);
            if (e.kind == K::pointer_up)
                if (auto callback = vm_->frame_rate_changed) callback(rate);
        }
        else {
            const auto ruler_bounds = ruler ? bounds : take(ruler_.snapshot()).bounds;
            const auto timing = vm_->timeline->state.get();
            const TimelineGrid grid(timing, ruler_bounds.width, vm_->timeline->zoom.get());
            auto seconds=grid.time_at(x + bounds.x - ruler_bounds.x);
            if (vm_->timeline->snap_enabled.get()) {
                if (!snap_error_.empty()) { vm_->status.set(snap_error_); return true; }
                const auto end = std::min(double(std::numeric_limits<int>::max()),
                                          std::round(timing.duration * timing.rate));
                const auto targets = timeline_snap_targets_within(snap_targets_, end);
                const auto planned=resolve_timeline_snap({true,seconds*grid.rate,grid.frame_width,
                    Metric::space8,targets,targets.size()});
                if (!planned) { vm_->status.set(std::string(planned.error())); return true; }
                seconds=planned->position/grid.rate;
            }
            vm_->timeline->scrub(seconds);
        }
        if (e.kind == K::pointer_up)
            dragging_ = false;
        return true;
    }
    return false;
}
} // namespace congregation::native

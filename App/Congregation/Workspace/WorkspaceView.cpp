#include "WorkspaceView.h"
#include "Shared/EditorLayout.h"
#include "Shared/Style.h"
#include "Tools/ToolPanel.h"
#include "Tools/ToolPanelCatalog.h"
#include "InspectorSegments.h"
#include "InspectorPanelBackend.h"
#include "GenerationChoiceView.h"
#include "InspectorPanelView.generated.h"
#include "BrushLibraryView.generated.h"
#include "AssetLibraryPanelView.generated.h"
#include "GradientInspectorView.generated.h"
#include "GlyphInspectorView.generated.h"
#include "HistogramInspectorView.generated.h"
#include "HistogramInspectorState.h"
#include "NavigatorInspectorView.generated.h"
#include "NavigatorInspectorState.h"
#include "InspectorRailView.generated.h"
#include "Assets/AssetLibraryBackend.h"
#include "Assets/SocietyAssets.h"
#include "Storage/SocietyFiles.h"
#include "Shared/OwnedWidgetStyle.h"
#include <LVUI>
#include <algorithm>
#include <array>
#include <cmath>
#include <iiSDKCore>
#include <tuple>

namespace congregation::native
{
namespace
{
using namespace owned_widgets;
using A = congregation::ui::Action;
void command(std::shared_ptr<congregation::ui::EditorBackend> vm, std::string name)
{
    if (auto callback = vm->command)
        callback(std::move(name));
}
void paint_alpha_rail(Widget widget, const std::shared_ptr<congregation::ui::EditorColor> &model)
{
    const auto snapshot = widget.snapshot();
    if (!snapshot)
        return;
    const auto color = model->current();
    const auto height = snapshot->bounds.height;
    ii::gui::WidgetDrawing drawing;
    for (int y = 0; y < int(height); ++y)
    {
        auto pixel = color;
        pixel.alpha = 1 - double(y) / std::max(1., double(height) - 1);
        const auto linear = editor::linear(pixel);
        drawing.panels.push_back({{0, float(y), Metric::size22, Metric::stroke1}, linear, linear});
    }
    const auto white = editor::linear(Color::textTitleHeader);
    drawing.panels.push_back(
        {{Metric::space2, float((1 - color.alpha) * std::max(0., double(height) - Metric::size3)),
          Metric::size18, Metric::size3},
         white,
         white,
         Metric::size3 / 2.0f});
    good(widget.set_drawing(std::move(drawing)));
}
} // namespace
WorkspaceView::WorkspaceView(std::shared_ptr<congregation::ui::EditorBackend> vm,
                             std::filesystem::path assets)
    : vm_(std::move(vm)), assets_(std::move(assets)), inspector_state_(std::make_shared<ui::InspectorPanelState>(vm_->generation))
{
    inspector_state_->generation_operation_source.set(ui::generation_choice_source(vm_->generation, false));
    inspector_state_->generation_model_source.set(ui::generation_choice_source(vm_->generation, true));
}
void WorkspaceView::build(ii::gui::WidgetBuilder &raw, ii::gui::Widget parent)
{
    using namespace owned_widgets;
    Builder b(raw);
    good(raw.retain(bindings_));
    const auto root = b.column(parent, "workspace");
    good(root.set_flex(1));
    const auto body = take(b.controls.hstack(
        root, "work-area",
        {.spacing = Metric::space0, .alignment = ii::gui::StackAlignment::stretch}));
    good(body.set_flex(1));
    const auto center = b.column(body, "canvas-and-timeline");
    good(center.set_flex(1));
    canvas(raw, center);
    timeline_ = std::make_shared<TimelineView>(vm_, assets_);
    timeline_->build(raw, center);
    good(raw.retain(timeline_));
    // The LVUI rail keeps its own bounded scroll viewport and selection state.
    auto rail = take(raw.content_host(body, "inspector-rail-host", {Metric::size22, 0}));
    inspector_rail_state_ = std::make_shared<ui::InspectorRailState>(vm_);
    auto rail_factories = lvui::native::BackendFactories{}.with<ui::InspectorRailBackend>(
        [state = inspector_rail_state_] { return ui::InspectorRailBackend(state); });
    std::shared_ptr<lvui_generated::InspectorRailView::Scope> rail_scope;
    good(rail.set_content([&](ii::gui::WidgetBuilder& builder) {
        return lvui_generated::InspectorRailView::build(builder, {}, {}, &rail_scope, rail_factories);
    }));
    if (!rail_scope) throw std::runtime_error("The inspector rail did not create its scope");
    inspector(raw, body);
}
void WorkspaceView::canvas(ii::gui::WidgetBuilder &raw, ii::gui::Widget parent)
{
    using namespace owned_widgets;
    Builder b(raw, "canvas/");
    auto root = b.column(parent, "canvas-document");
    borders(root, false, true);
    good(root.set_flex(1));
    constexpr auto center_width =
        Metric::windowWidth - editor::tool_rail_width - Metric::inspectorWidth;
    auto body = take(b.controls.hstack(
        root, "canvas-surface",
        {.spacing = Metric::space0, .alignment = ii::gui::StackAlignment::stretch}));
    good(body.set_flex(1));
    auto canvas = take(b.controls.event_listener(
        body, "canvas", {center_width, Metric::size692}, [vm = vm_](const auto &e)
        { return vm->canvas_input(e); }, [vm = vm_](const auto &r) { vm->canvas_resize(r); }));
    good(canvas.set_flex(1));
    auto paint_layers = take(raw.content_host(canvas, "canvas-paint-layers",
                                              {center_width, Metric::size692}));
    good(paint_layers.set_frame({0, 0, center_width, Metric::size692}));
    good(paint_layers.set_content_input_passthrough(true));
    auto foot = b.row(root, "canvas-footer", 0, Metric::size26, Metric::space4);
    b.icon(foot, "zoom-out", "imagezoomOut", [vm = vm_] { vm->zoom_out(); });
    auto zoom = take(b.controls.combo_box(foot, "canvas-zoom",
                                          {.text = vm_->zoom.get(),
                                           .tone = ii::gui::ButtonTone::borderless,
                                           .arrow = ii::gui::StepperArrow::down,
                                           .width = Metric::size97},
                                          {.clicked = [vm = vm_] { vm->fit(); }}));
    good(bind_text(*bindings_, zoom, vm_->zoom));
    b.icon(foot, "zoom-in", "imagezoomIn", [vm = vm_] { vm->zoom_in(); });
    b.icon(foot, "canvas-rotate", "rotate-view", [vm = vm_] { command(vm, "reset-view"); });
    take(b.controls.input_field(foot, "canvas-angle",
                                {.text = "0.0°",
                                 .read_only = true,
                                 .width = Metric::size56}));
    b.icon(foot, "canvas-flip", "flip-horizontal", [vm = vm_] { command(vm, "flip-horizontal"); });
    b.space(foot);
    auto info = b.label(foot, vm_->document_info.get(), Metric::textCaption);
    good(ii::gui::bind_text(*bindings_, info, vm_->document_info));
}
void WorkspaceView::inspector(ii::gui::WidgetBuilder &raw, ii::gui::Widget parent)
{
    using namespace owned_widgets;
    Builder b(raw, "inspector/");
    auto root = b.column(parent, "inspector", Metric::inspectorWidth, 0);
    const auto weak = weak_from_this();
    auto tool = b.column(root, "tool-detail");
    good(tool.set_flex(1));
    option_panels_.resize(inspector_segments.size());
    option_panels_[inspector_tool] = tool;
    auto color =
        b.column(tool, "color-picker-panel", 0, Metric::size265, Metric::space8, Metric::space8);
    good(bindings_->bind(color, vm_->inspected_tool, [](Widget panel, const std::string& tool) {
        const auto* design = tool_panels::find(tool);
        return panel.set_visible(design && design->color_picker);
    }));
    borders(color, false, false, true);
    auto divider = b.column(color, "color-divider", 0, Metric::stroke1);
    editor::panel(divider, editor::surface_panel);
    auto colorTitle = b.row(color, {}, 0, Metric::size20);
    b.label(colorTitle, "Color picker");
    b.space(colorTitle);
    take(b.controls.combo_box(
        colorTitle, "color-space",
        {.text = "HSB", .arrow = ii::gui::StepperArrow::up_down, .width = Metric::size60}));
    auto fields = b.row(color, "color-fields", 0, Metric::size156, Metric::space8);
    const auto color_surface = [&](std::string_view id, lvui::ColorSurfaceKind kind,
                                   double width, double height) {
        lvui::native::ColorSurfaceInput input;
        input.source = vm_->color_source.get();
        input.configuration.kind = kind;
        input.configuration.width = width;
        input.configuration.height = height;
        auto surface = take(lvui_host::ColorSurface::create(
            raw, fields, id, input, [vm = vm_](ii::gui::WidgetColor value) { vm->color_edited(value); }));
        const auto update = [vm = vm_, surface, input]() {
            auto next = input;
            next.source = vm->color_source.get();
            next.source_revision = vm->color_revision.get();
            return surface.set_options(next);
        };
        good(bindings_->bind(surface.root(), vm_->color_revision,
                             [update](Widget, const auto&) { return update(); }));
        good(bindings_->bind(surface.root(), vm_->color_source,
                             [update](Widget, const auto&) { return update(); }));
    };
    color_surface("color-saturation-brightness", lvui::ColorSurfaceKind::saturation_brightness,
                  Metric::size276, Metric::colorFieldHeight);
    color_surface("color-hue", lvui::ColorSurfaceKind::hue_rail, Metric::size22, Metric::size156);
    auto alphaRail = take(
        b.controls.event_listener(fields, "color-transparency", {Metric::size22, Metric::size156}));
    good(alphaRail.set_layout_handler([alphaRail, model = vm_->color](ii::gui::Rect)
                                      { paint_alpha_rail(alphaRail, model); }));
    good(alphaRail.set_input_handler(
        [alphaRail, model = vm_->color](const ii::gui::WidgetInput &event) -> ii::core::Result<bool>
        {
            using K = ii::gui::WidgetInputKind;
            if (event.kind == K::pointer_down || event.kind == K::pointer_move ||
                event.kind == K::pointer_up)
            {
                if (event.kind == K::pointer_move && !event.buttons)
                    return false;
                const auto rect = take(alphaRail.snapshot()).bounds;
                if (rect.height <= 0) return false;
                // The event dispatcher supplies a position relative to this
                // widget even when the inspector is inside a scrolled or
                // embedded content host. Snapshot bounds can be in a different
                // coordinate space, so subtracting them from event.y shifts
                // the selected opacity by the host offset.
                const auto localY = event.local_position ? event.local_position->y : event.y - rect.y;
                good(model->set_alpha(std::clamp(1 - localY / rect.height, 0., 1.)));
                if (event.kind == K::pointer_down)
                    good(alphaRail.focus());
                return true;
            }
            if (event.kind == K::key_down &&
                (event.key == ii::gui::WidgetKey::up || event.key == ii::gui::WidgetKey::down))
            {
                good(model->set_alpha(std::clamp(model->current().alpha +
                                   (event.key == ii::gui::WidgetKey::up ? .01 : -.01), 0., 1.)));
                return true;
            }
            return false;
        }));
    auto opacityGroup = b.column(color, {}, 0, Metric::size48, Metric::space4);
    auto opacityRow = b.row(opacityGroup);
    b.label(opacityRow, "Opacity");
    b.space(opacityRow);
    auto opacityValue =
        take(b.controls.input_field(opacityRow, "color-alpha-value",
                                    {.text = "100%",
                                     .read_only = true,
                                     .width = Metric::size106}));
    // The shared horizontal control edits the active brush profile when the
    // brush settings are mounted. The color rail still edits foreground alpha.
    const auto uses_brush_opacity = [vm = vm_]
    {
        return tool_panels::uses_brush_parameters(vm->inspected_tool.get());
    };
    auto opacitySlider = take(b.controls.slider(
        opacityGroup, "color-alpha",
        {.value = 1,
         .width = Metric::inspectorWidth - 2 * Metric::space8,
         .accessibility_name = "Opacity",
         .size = lvui::SliderSize::mini},
        [vm = vm_, uses_brush_opacity](double value)
        {
            if (uses_brush_opacity()) vm->set_opacity(value);
            else good(vm->color->set_alpha(value));
        }));
    const auto show_opacity = [opacityValue, opacitySlider](double value) -> ii::core::Result<void>
    {
        if (auto result = opacityValue.set_text(ii::core::format_decimal(std::round(value * 100)) + "%"); !result)
            return result;
        return opacitySlider.set_value(value);
    };
    good(bindings_->bind(opacityValue, vm_->inspected_tool,
        [vm = vm_, show_opacity](Widget, const std::string& tool)
        {
            return show_opacity(tool_panels::uses_brush_parameters(tool) ? vm->opacity.get() : vm->current_color.get().alpha);
        }));
    good(bindings_->bind(opacityValue, vm_->opacity,
        [uses_brush_opacity, show_opacity](Widget, double value) -> ii::core::Result<void>
        {
            return uses_brush_opacity() ? show_opacity(value) : ii::core::Result<void>{};
        }));
    good(bindings_->bind(opacityValue, vm_->current_color,
        [model = vm_->color, alphaRail, uses_brush_opacity, show_opacity](Widget, const ii::gui::WidgetColor &color)
        {
            paint_alpha_rail(alphaRail, model);
            return uses_brush_opacity() ? ii::core::Result<void>{} : show_opacity(color.alpha);
        }));
    (void)build_tool_panel(raw, tool, vm_);
    auto document = take(raw.content_host(root, "document-detail"));
    good(document.set_flex(1));
    option_panels_[inspector_document] = document;
    auto assets = take(raw.content_host(root, "asset-detail"));
    good(assets.set_flex(1));
    option_panels_[inspector_assets] = assets;
    asset_library_state_->set_actor_location(discover_actor_templates(assets_.parent_path()));
    asset_library_state_->insert_society_image = [weak](const fs::path& path) {
        if (auto s = weak.lock(); s && s->vm_->asset_inserted) s->vm_->asset_inserted(path);
    };
    refresh_assets();
    good(bindings_->bind(assets, vm_->asset_root, [weak](Widget, const std::string&) -> ii::core::Result<void> {
        if (auto s = weak.lock()) s->refresh_assets();
        return {};
    }));
    good(bindings_->bind(assets, vm_->society_storage_revision, [weak](Widget, std::int64_t) -> ii::core::Result<void> {
        if (auto s = weak.lock()) s->refresh_assets();
        return {};
    }));
    // Generic designed panels are mounted on first selection, not at startup.
    for (std::size_t i = 0; i < inspector_segments.size(); ++i) {
        if (i == inspector_tool || i == inspector_assets || i == inspector_document) continue;
        auto host = take(raw.content_host(root, "inspector-state-" + std::to_string(i)));
        good(host.set_flex(1));
        option_panels_[i] = host;
    }
    // Initial visibility is established once. Later selection changes touch
    // only the outgoing and incoming panel and their two segment buttons.
    for (std::size_t i = 0; i < option_panels_.size(); ++i)
        good(option_panels_[i].set_visible(i == inspector_tool));
    active_inspector_ = inspector_tool;
    good(bindings_->bind(
        root, vm_->option_tab,
        [weak](Widget, const int &index) -> ii::core::Result<void>
        {
            if (auto s = weak.lock()) {
                if (index < 0 || std::size_t(index) >= s->option_panels_.size()) return ii::core::Result<void>{};
                const auto next = std::size_t(index);
                if (s->active_inspector_ && *s->active_inspector_ == next) return ii::core::Result<void>{};
                if (s->active_inspector_) {
                    good(s->option_panels_[*s->active_inspector_].set_visible(false));
                    if (*s->active_inspector_ == inspector_assets && s->asset_inspector_mounted_) {
                        auto viewport = take(s->option_panels_[inspector_assets].content_item("asset-list-scroll"));
                        s->asset_library_state_->remember_scroll(take(viewport.snapshot()).scroll_offset);
                        s->asset_restore_content_height_.reset();
                        good(s->option_panels_[inspector_assets].clear_content());
                        s->asset_inspector_mounted_ = false;
                    }
                }
                if (next == inspector_assets) {
                    s->refresh_assets();
                    s->mount_asset_inspector();
                } else {
                    s->mount_designed_inspector(next);
                }
                good(s->option_panels_[next].set_visible(true));
                s->active_inspector_ = next;
            }
            return {};
        }));
}
// Preserve the directory state while retiring inactive row widgets.
void WorkspaceView::mount_asset_inspector()
{
    if (asset_inspector_mounted_) return;
    const auto weak = weak_from_this();
    auto factories = lvui::native::BackendFactories{}.with<ui::AssetLibraryBackend>(
        [state = asset_library_state_, editor = vm_, weak] {
            return ui::AssetLibraryBackend(state, editor, [weak](int index) {
                if (auto owner = weak.lock()) owner->select_asset_source(index);
            });
        });
    std::shared_ptr<lvui_generated::AssetLibraryPanelView::Scope> scope;
    good(option_panels_[inspector_assets].set_content([&](ii::gui::WidgetBuilder& builder) {
        return lvui_generated::AssetLibraryPanelView::build(builder, {}, {}, &scope, factories);
    }));
    if (!scope) throw std::runtime_error("The asset library did not create its scope");
    auto viewport = take(option_panels_[inspector_assets].content_item("asset-list-scroll"));
    good(viewport.set_scroll_offset(asset_library_state_->remembered_scroll()));
    asset_inspector_mounted_ = true;
}
// Wait for the incoming keyed directory rows before restoring their viewport.
void WorkspaceView::select_asset_source(int index)
{
    if (!asset_inspector_mounted_ || index < 0 || index > 1 || index == asset_library_state_->source.get()) return;
    auto host = option_panels_[inspector_assets];
    auto viewport = take(host.content_item("asset-list-scroll"));
    if (!asset_restore_content_height_)
        asset_library_state_->remember_scroll(take(viewport.snapshot()).scroll_offset);
    asset_library_state_->select_source(index);
    const auto count = asset_library_state_->rows.get().size();
    asset_restore_content_height_ = count == 0 ? 0.0 :
        double(count) * (Metric::size22 + Metric::space4) - Metric::space4;
    auto rows = take(host.content_item("asset-directory-rows"));
    good(rows.set_measure_handler({}));
    const auto weak = weak_from_this();
    good(rows.set_measure_handler([weak](const ii::gui::WidgetMeasurement& measurement) {
        auto owner = weak.lock();
        if (!owner || !owner->asset_inspector_mounted_ || !owner->asset_restore_content_height_ ||
            measurement.natural.height + 0.5 < *owner->asset_restore_content_height_) return;
        owner->asset_restore_content_height_.reset();
        auto scroll = take(owner->option_panels_[inspector_assets].content_item("asset-list-scroll"));
        good(scroll.set_scroll_offset(owner->asset_library_state_->remembered_scroll()));
    }));
}
void WorkspaceView::mount_designed_inspector(std::size_t index)
{
    if (index == inspector_tool || index == inspector_assets) return;
    inspector_state_->selected_content = vm_->selected_content;
    inspector_last_used_[index] = ++inspector_use_clock_;
    if (inspector_mounted_[index]) return;
    // The GUI domain has a finite widget budget. Keep a small cache of recent
    // design views, releasing only the least recently used inactive view.
    constexpr std::size_t cache_limit = 2;
    std::size_t mounted_count = 0;
    std::optional<std::size_t> oldest;
    for (std::size_t i = 0; i < inspector_mounted_.size(); ++i) {
        if (!inspector_mounted_[i]) continue;
        ++mounted_count;
        if (active_inspector_ && *active_inspector_ == i) continue;
        if (!oldest || inspector_last_used_[i] < inspector_last_used_[*oldest]) oldest = i;
    }
    if (mounted_count >= cache_limit && oldest) {
        good(option_panels_[*oldest].clear_content());
        inspector_mounted_[*oldest] = false;
        if (*oldest == inspector_gradient) gradient_inspector_state_.reset();
    }
    if (index == inspector_glyph) {
        auto factories = lvui::native::BackendFactories{}.with<ui::InspectorPanelBackend>(
            [state = inspector_state_] { return ui::InspectorPanelBackend(inspector_glyph, state); });
        std::shared_ptr<lvui_generated::GlyphInspectorView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::GlyphInspectorView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The glyph inspector did not create its scope");
        inspector_mounted_[index] = true;
        return;
    }
    if (index == inspector_navigator) {
        auto factories = lvui::native::BackendFactories{}.with<ui::NavigatorInspectorBackend>(
            [model = vm_] { return ui::NavigatorInspectorBackend(model, Color::surfacePanel, Color::textBody, Color::purple); });
        std::shared_ptr<lvui_generated::NavigatorInspectorView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::NavigatorInspectorView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The navigator inspector did not create its scope");
        inspector_mounted_[index] = true;
        return;
    }
    if (index == inspector_histogram) {
        auto factories = lvui::native::BackendFactories{}.with<ui::HistogramInspectorBackend>(
            [selection = vm_->selected_content] { return ui::HistogramInspectorBackend(Color::textBody, selection); });
        std::shared_ptr<lvui_generated::HistogramInspectorView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::HistogramInspectorView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The histogram inspector did not create its scope");
        inspector_mounted_[index] = true;
        return;
    }
    if (index == inspector_gradient) {
        gradient_inspector_state_ = std::make_shared<ui::GradientInspectorState>(
            vm_->gradient_settings, std::uint32_t(Metric::inspectorWidth - 2 * Metric::space8));
        auto factories = lvui::native::BackendFactories{}.with<ui::GradientInspectorBackend>(
            [state = gradient_inspector_state_, selection = vm_->selected_content] { return ui::GradientInspectorBackend(state, selection); });
        std::shared_ptr<lvui_generated::GradientInspectorView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::GradientInspectorView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The gradient inspector did not create its scope");
        inspector_mounted_[index] = true;
        return;
    }
    auto name = std::shared_ptr<ii::core::Observable<std::string>>(vm_, &vm_->title);
    auto summary = std::shared_ptr<ii::core::Observable<std::string>>(vm_, &vm_->document_info);
    if (index == inspector_brush_library && !brush_study_previews_)
        brush_study_previews_ = std::make_shared<BrushStudyPreviews>(load_brush_study_previews(assets_));
    auto factories = lvui::native::BackendFactories{}.with<ui::InspectorPanelBackend>(
        [index, state = inspector_state_, name, summary, previews = brush_study_previews_,
         brushes = vm_->saved_brushes, patterns = vm_->saved_patterns, shapes = vm_->saved_shapes] {
            return ui::InspectorPanelBackend(static_cast<int>(index), state, name, summary, previews, brushes, patterns, shapes);
        });
    if (index == inspector_brush_library) {
        std::shared_ptr<lvui_generated::BrushLibraryView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::BrushLibraryView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The brush library did not create its scope");
    } else {
        std::shared_ptr<lvui_generated::InspectorPanelView::Scope> scope;
        good(option_panels_[index].set_content([&](ii::gui::WidgetBuilder& builder) {
            return lvui_generated::InspectorPanelView::build(builder, {}, {}, &scope, factories);
        }));
        if (!scope) throw std::runtime_error("The inspector panel did not create its scope");
    }
    inspector_mounted_[index] = true;
}
void WorkspaceView::refresh_assets()
{
    const auto configured = vm_->asset_root.get();
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Before a Society selection has been validated on the recovery worker,
    // do not probe a possibly disconnected mount from the window thread.
    // A separately configured asset location remains under the user's control.
    if (configured.empty() && !vm_->society_local_record.get().empty() &&
        vm_->society_storage_revision.get()==0) {
        asset_library_state_->set_society_location({{},"Society storage is reconnecting or unavailable"});
        return;
    }
#endif
    auto listing = society_assets(society_registry(), configured.empty() ? fs::path{} : fs::u8path(configured), false);
    if (configured.empty() && !listing.error.empty() && !vm_->society_local_record.get().empty()) {
        const auto files=SocietyFiles::discover(fs::u8path(vm_->society_local_record.get()));
        if (files) listing=society_assets({},files->root().parent_path()/"Asset Library",false);
    }
    asset_library_state_->set_society_location({std::move(listing.root), std::move(listing.error)});
}
void WorkspaceView::refresh_document(const iiSharedCanvas::Document &doc,
                                     const std::string &selected)
{
    if (timeline_)
        timeline_->refresh_document(doc, selected);
}
void WorkspaceView::apply_document_change(const iiSharedCanvas::Document &doc,
                                          const std::string &selected,
                                          const DocumentChange &change)
{
    if (timeline_) timeline_->apply_document_change(doc, selected, change);
}
void WorkspaceView::refresh_frame(const iiSharedCanvas::Document &doc, int frame)
{
    if (timeline_) timeline_->refresh_frame(doc, frame);
}
void WorkspaceView::select_layer(const std::string &selected)
{
    if (timeline_) timeline_->select_layer(selected);
}
void WorkspaceView::select_layers(const std::string& selected, std::vector<std::string> ids)
{
    if (timeline_) timeline_->select_layers(selected, std::move(ids));
}
bool WorkspaceView::begin_layer_rename()
{
    return timeline_ && timeline_->begin_rename();
}
} // namespace congregation::native

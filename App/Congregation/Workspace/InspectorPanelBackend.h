#pragma once

#include "Workspace/InspectorPanelCatalog.h"
#include "Workspace/InspectorChoiceGeometry.h"
#include "Workspace/InspectorActionGeometry.h"
#include "Workspace/GenerationVideoCatalog.h"
#include "Workspace/DocumentPropertiesCatalog.h"
#include "Workspace/BrushStudyCatalog.h"
#include "Workspace/BrushStudyPreviews.h"
#include "Workspace/SavedBrushList.h"
#include "Workspace/SavedPatternList.h"
#include "Workspace/SavedShapeList.h"
#include "Workspace/InspectorSegments.h"
#include "Document/SelectedContent.h"
#include <iiSDKCore>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {

// User-entered generation text belongs to the panel state, not its mounted view.
struct InspectorPanelState final {
    ii::core::Observable<std::string> prompt{""};
    ii::core::Observable<std::string> negative_prompt{""};
    ii::core::Observable<bool> video{false};
    ii::core::Observable<int> document_section{0};
    std::shared_ptr<native::SelectedContentContext> selected_content;
};

// Immutable presentation of one designed field. Runtime-backed controls can
// later supply their own model without treating Figma sample values as data.
struct InspectorPanelRow final {
    std::string id;
    std::string kind;
    std::string label;
    std::string section;
    std::shared_ptr<const ii::gui::RasterImage> preview;
    std::string value{"—"};
    std::string placeholder;
    bool first_section = false;
    std::string example;
    std::string action_label;
    double control_width = 0;
    // Figma control appearance; unconnected controls still have no model action.
    bool control_enabled = true;
};

// Provides the designed contents for a single inspector state.
class InspectorPanelBackend final {
    std::shared_ptr<InspectorPanelState> state_;
    std::shared_ptr<ii::core::Observable<std::string>> document_name_;
    std::shared_ptr<ii::core::Observable<std::string>> document_summary_;
    std::shared_ptr<const native::BrushStudyPreviews> brush_previews_;
    std::shared_ptr<SavedBrushList> saved_brush_list_;
    std::shared_ptr<SavedPatternList> saved_pattern_list_;
    std::shared_ptr<SavedShapeList> saved_shape_list_;
    int state_id_;
  public:
    explicit InspectorPanelBackend(int state, std::shared_ptr<InspectorPanelState> panel_state = std::make_shared<InspectorPanelState>(),
        std::shared_ptr<ii::core::Observable<std::string>> name = std::make_shared<ii::core::Observable<std::string>>(""),
        std::shared_ptr<ii::core::Observable<std::string>> summary = std::make_shared<ii::core::Observable<std::string>>(""),
        std::shared_ptr<const native::BrushStudyPreviews> previews = {},
        std::shared_ptr<SavedBrushList> brushes = std::make_shared<SavedBrushList>(),
        std::shared_ptr<SavedPatternList> patterns = std::make_shared<SavedPatternList>(),
        std::shared_ptr<SavedShapeList> shapes = std::make_shared<SavedShapeList>())
        : state_(std::move(panel_state)), document_name_(std::move(name)), document_summary_(std::move(summary)),
          brush_previews_(std::move(previews)), saved_brush_list_(std::move(brushes)),
          saved_pattern_list_(std::move(patterns)), saved_shape_list_(std::move(shapes)), state_id_(state),
          prompt(state_->prompt), negative_prompt(state_->negative_prompt), video(state_->video),
          document_section(state_->document_section), document_name(*document_name_), document_summary(*document_summary_),
          saved_brushes(saved_brush_list_->entries), has_saved_brushes(saved_brush_list_->has_entries),
          saved_patterns(saved_pattern_list_->entries), has_saved_patterns(saved_pattern_list_->has_entries),
          has_selected_pattern(saved_pattern_list_->has_selection), saved_shapes(saved_shape_list_->entries),
          has_saved_shapes(saved_shape_list_->has_entries), has_selected_shape(saved_shape_list_->has_selection) {
        if (state < 0 || state >= static_cast<int>(native::inspector_segments.size())) return;
        title = native::inspector_segments[static_cast<std::size_t>(state)].name;
        for (const auto& field : native::inspector_fields)
            if (field.state == state && !field.example.empty()) { design_example = true; break; }
        update_rows();
    }
    std::string title;
    bool design_example = false;
    ii::core::Observable<std::vector<std::shared_ptr<InspectorPanelRow>>> rows{std::vector<std::shared_ptr<InspectorPanelRow>>{}};
    ii::core::Observable<std::string>& prompt;
    ii::core::Observable<std::string>& negative_prompt;
    ii::core::Observable<bool>& video;
    ii::core::Observable<int>& document_section;
    ii::core::Observable<std::string>& document_name;
    ii::core::Observable<std::string>& document_summary;
    ii::core::Observable<std::vector<std::shared_ptr<SavedBrushChoice>>>& saved_brushes;
    ii::core::Observable<bool>& has_saved_brushes;
    ii::core::Observable<std::vector<std::shared_ptr<SavedPatternChoice>>>& saved_patterns;
    ii::core::Observable<bool>& has_saved_patterns;
    ii::core::Observable<bool>& has_selected_pattern;
    ii::core::Observable<std::vector<std::shared_ptr<SavedShapeChoice>>>& saved_shapes;
    ii::core::Observable<bool>& has_saved_shapes;
    ii::core::Observable<bool>& has_selected_shape;

    // An apply request contains only the selected identity and its catalog
    // generation. The window checks both before accessing a document.
    void apply_saved_pattern() {
        if (!saved_pattern_list_->has_selection.get()) return;
        const auto slot = saved_pattern_list_->apply_request;
        if (!slot || slot->get().sequence == std::numeric_limits<std::uint64_t>::max()) return;
        slot->set({saved_pattern_list_->selected_id.get(), saved_pattern_list_->selected_generation.get(),
                   slot->get().sequence + 1});
    }

    // The owner validates the selected identity and generation before use.
    void apply_saved_shape() {
        if (!saved_shape_list_->has_selection.get()) return;
        const auto slot = saved_shape_list_->apply_request;
        if (!slot || slot->get().sequence == std::numeric_limits<std::uint64_t>::max()) return;
        slot->set({saved_shape_list_->selected_id.get(), saved_shape_list_->selected_generation.get(),
                   slot->get().sequence + 1});
    }

    // Expose the same application-owned selection to any inspector consumer.
    [[nodiscard]] std::shared_ptr<native::SelectedContentContext> selection_context() const { return state_->selected_content; }
    // Deliver selected canonical objects only for the duration of the visitor.
    [[nodiscard]] bool consume_selection(const native::SelectedContentVisitor& visitor) const {
        return state_->selected_content && state_->selected_content->consume(visitor);
    }

    // The existing document summary begins with dimensions followed by a separator.
    [[nodiscard]] std::string pixel_dimensions(const std::string& summary) const {
        if (summary.empty()) return "—";
        const auto end = summary.find(" · ");
        return end == std::string::npos || end == 0 ? "—" : summary.substr(0, end);
    }

    // Record edits without initiating a generation request.
    void set_prompt(std::string value) { prompt.set(std::move(value)); }
    void set_negative_prompt(std::string value) { negative_prompt.set(std::move(value)); }
    // Change the designed mode and rebuild only its field list.
    void select_image() { select_mode(false); }
    void select_video() { select_mode(true); }
    // Switch the three designed document-property projections.
    void select_document_information() { select_document_section(0); }
    void select_document_contents() { select_document_section(1); }
    void select_document_storage() { select_document_section(2); }

  private:
    void select_mode(bool use_video) {
        if (state_id_ != native::inspector_generation || video.get() == use_video) return;
        video.set(use_video);
        update_rows();
    }
    void select_document_section(int section) {
        if (state_id_ != native::inspector_document || document_section.get() == section) return;
        document_section.set(section);
        update_rows();
    }
    void update_rows() {
        std::vector<std::shared_ptr<InspectorPanelRow>> result;
        if (state_id_ == native::inspector_brush_library) {
            const auto append = [&](std::string id, std::string kind, std::string label, std::string section,
                                    std::shared_ptr<const ii::gui::RasterImage> preview = {}) {
                result.push_back(std::make_shared<InspectorPanelRow>(InspectorPanelRow{
                    std::move(id), std::move(kind), std::move(label), std::move(section), std::move(preview)}));
            };
            append("brush-notice", "notice", "Stroke previews are design studies", "");
            append("brush-controls", "section", "Brushes", "Brushes");
            append("brush-search", "brush_search", "Search", "Brushes");
            append("brush-source", "brush_source", "Library", "Brushes");
            std::string_view group;
            std::size_t i = 0;
            for (const auto& study : native::brush_studies) {
                if (study.group != group) {
                    group = study.group;
                    append("brush-group-" + std::to_string(i), "section", std::string(group), std::string(group));
                }
                append("brush-study-" + std::to_string(i++), "brush_study", std::string(study.name),
                       std::string(group), brush_previews_ ? (*brush_previews_)[study.preview] : nullptr);
            }
            rows.set(std::move(result));
            return;
        }
        std::size_t index = 0;
        std::string section;
        const auto add = [&](const native::InspectorField& field) {
            if (field.state != state_id_) return;
            auto label = field.label;
            if (field.kind == native::InspectorFieldKind::section && label.starts_with("Section / ")) label.remove_prefix(10);
            const bool first_section = field.kind == native::InspectorFieldKind::section && section.empty();
            if (field.kind == native::InspectorFieldKind::section) section = label;
            const auto mode = state_id_ == native::inspector_document ? "document-" + std::to_string(document_section.get()) + "-" :
                std::string(video.get() && state_id_ == native::inspector_generation ? "video-" : "image-");
            result.push_back(std::make_shared<InspectorPanelRow>(InspectorPanelRow{
                mode + std::to_string(index++), kind_name(field.kind), std::string(label), section, {}, std::string(field.value), std::string(field.placeholder), first_section, std::string(field.example), std::string(field.action_label),
                field.kind == native::InspectorFieldKind::choice ? native::inspector_example_choice_width(field.example) :
                field.kind == native::InspectorFieldKind::button ? native::inspector_example_action_width(field.label) : 0,
                !(state_id_ == native::inspector_generation && field.kind == native::InspectorFieldKind::input &&
                  (video.get() ? (field.label == "Seed" || field.label == "Interpolation factor") : field.label == "Refiner switch"))}));
        };
        if (state_id_ == native::inspector_generation && video.get())
            for (const auto& field : native::generation_video_fields) add(field);
        else if (state_id_ == native::inspector_document && document_section.get() == 1)
            for (const auto& field : native::document_contents_fields) add(field);
        else if (state_id_ == native::inspector_document && document_section.get() == 2)
            for (const auto& field : native::document_storage_fields) add(field);
        else
            for (const auto& field : native::inspector_fields) add(field);
        rows.set(std::move(result));
    }
    // Converts the design catalogue's closed enum into the declarative view's discriminator.
    static std::string kind_name(native::InspectorFieldKind kind) {
        using K = native::InspectorFieldKind;
        switch (kind) {
        case K::section: return "section";
        case K::value: return "value";
        case K::choice: return "choice";
        case K::input: return "input";
        case K::check: return "check";
        case K::slider: return "slider";
        case K::button: return "button";
        case K::preview: return "preview";
        }
        return "value";
    }
};

} // namespace congregation::ui

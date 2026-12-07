#pragma once
#include "Workspace/EditorBackend.h"
#include "Shared/OwnedWidgetStyle.h"
#include "LayerPreview.h"
#include "LayerIsolationFilter.h"
#include "Document/DocumentChange.h"
#include <filesystem>
#include <unordered_set>
#include <utility>
namespace iiSharedCanvas
{
struct Document;
struct LayerGroup;
}
namespace congregation::native
{
class TimelineView final : public std::enable_shared_from_this<TimelineView>
{
  public:
    TimelineView(std::shared_ptr<congregation::ui::EditorBackend>, std::filesystem::path);
    ii::gui::Widget build(ii::gui::WidgetBuilder&, ii::gui::Widget);
    void refresh_document(const iiSharedCanvas::Document&, const std::string&);
    void refresh_frame(const iiSharedCanvas::Document&, int);
    void apply_document_change(const iiSharedCanvas::Document&, const std::string&, const DocumentChange&);
    void select_layer(const std::string&);
    // Publish caller-owned selection IDs into this owner-thread view; the
    // retained copy never acquires document mutation authority.
    void select_layers(const std::string&, std::vector<std::string>);
    // Open the existing single-field editor for the selected row. The view
    // owns the pending text; false leaves the document and history untouched.
    bool begin_rename();

  private:
    struct Row
    {
        struct SequenceClip final {
            std::string id,name;
            double first_frame=0,end_frame=0;
            bool enabled=false,through_before=false,through_after=false;
            friend bool operator==(const SequenceClip&,const SequenceClip&)=default;
        };
        struct SequenceTransition final {
            std::string id,name;
            double first_frame=0,end_frame=0;
            bool enabled=false;
            std::string from_clip_id,to_clip_id;
            friend bool operator==(const SequenceTransition&,const SequenceTransition&)=default;
        };
        std::string id, name, icon, mode;
        double opacity = 1;
        bool visible = true;
        std::vector<int> keys;
        bool audio = false;
        bool has_mask = false;
        // Group raster coverage is selectable independently of projected
        // child rows; vector coverage is indicated without borrowing an asset.
        bool has_group_mask = false, has_group_vector_mask = false;
        std::optional<LayerPreviewKey> preview_key;
        std::shared_ptr<const ii::gui::RasterImage> preview;
        // Occupied cells are independent of pixel opacity and playhead position.
        std::optional<iiSharedCanvas::LayerFrameRange> content_frames;
        // This projection carries no ownership of the document's hierarchy.
        bool group = false;
        std::size_t depth = 0;
        std::string parent;
        bool sequence=false;
        std::vector<SequenceClip> sequence_clips;
        std::vector<SequenceTransition> sequence_transitions;
        friend bool operator==(const Row&, const Row&) = default;
    };
    // Project one document layer onto its retained timeline row.
    void update_layer(Row&, const iiSharedCanvas::Document&, const iiSharedCanvas::Layer&,
                      iiSharedCanvas::FrameIndex, bool force_pixels, bool update_keys);
    // Project borrowed group metadata or toggle only the view's disclosure.
    void update_group(Row&, const iiSharedCanvas::LayerGroup&);
    // Replace the detached timing projection whenever its document changes.
    // Failure discards stale boundaries and never mutates the document.
    void refresh_snap_targets(const iiSharedCanvas::Document&);
    void toggle_group(std::size_t slot);
    void paint(bool update_rows = true);
    void paint_row(std::size_t);
    void paint_rows(const std::vector<std::size_t>&);
    // Rebuild the window-local projection while retaining document row owners.
    void update_visible_rows();
    void cancel_rename();
    void commit_rename();
    // Cancel only the window-owned drag and its owner ticket; document state
    // is never changed until the owner accepts the final pointer position.
    void cancel_sequence_drag();
    ii::core::Result<bool> input(const ii::gui::WidgetInput&, bool ruler);
    std::shared_ptr<congregation::ui::EditorBackend> vm_;
    std::filesystem::path assets_;
    std::vector<Row> rows_;
    std::vector<double> snap_targets_;
    std::string snap_error_{"Timeline timing is unavailable"};
    // Each displayed position maps to a stable row until the next rebuild.
    std::vector<std::size_t> visible_rows_;
    std::string selected_;
    std::vector<std::string> selected_layers_;
    std::unordered_set<std::string> collapsed_groups_;
    ii::gui::Widget ruler_, body_, scroll_, play_, rename_, playhead_;
    ii::gui::Widget name_search_controls_;
    std::vector<ii::gui::Widget> row_slots_;
    // Each retained row owns a real LVUI button for its optional raster mask.
    std::vector<ii::gui::Widget> row_masks_;
    // Each disclosure is an LVUI control and owns no group data.
    std::vector<ii::gui::Widget> row_expand_open_, row_expand_closed_;
    std::vector<std::size_t> slot_rows_;
    std::optional<owned_widgets::InputHandle> time_, rename_field_, name_search_field_;
    std::string rename_text_, rename_key_, rename_original_, drag_layer_;
    double drag_start_y_ = 0;
    std::shared_ptr<ii::gui::BindingScope> bindings_ = std::make_shared<ii::gui::BindingScope>();
    std::shared_ptr<const ii::gui::RasterImage> marker_;
    double offset_ = 0, down_y_ = 0;
    double unfiltered_offset_ = 0;
    int down_rate_ = 24;
    std::optional<std::pair<double, double>> row_timing_;
    bool dragging_ = false, rate_drag_ = false;
    bool previous_filter_active_ = false;
    bool sequence_mode_ = false;
    std::string drag_sequence_track_,drag_sequence_clip_;
    double drag_sequence_x_=0,drag_sequence_y_=0;
    bool sequence_drag_started_=false,sequence_drag_deferred_selection_=false;
    std::optional<SequenceMovePreview> sequence_drag_preview_;
    // Detached display-frame coordinates; the authoritative range remains in
    // the document and is refreshed after each revision or undo.
    std::optional<std::pair<double,double>> sequence_work_area_;
    std::optional<ii::runtime::Clock::time_point> last_frame_;
};
} // namespace congregation::native

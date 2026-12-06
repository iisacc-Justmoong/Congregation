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
        std::string id, name, icon, mode;
        double opacity = 1;
        bool visible = true;
        std::vector<int> keys;
        bool audio = false;
        bool has_mask = false;
        // Group coverage is a passive indicator: raster-mask editing controls
        // accept layer identities and must not receive structural group IDs.
        bool has_group_mask = false;
        std::optional<LayerPreviewKey> preview_key;
        std::shared_ptr<const ii::gui::RasterImage> preview;
        // Occupied cells are independent of pixel opacity and playhead position.
        std::optional<iiSharedCanvas::LayerFrameRange> content_frames;
        // This projection carries no ownership of the document's hierarchy.
        bool group = false;
        std::size_t depth = 0;
        std::string parent;
        friend bool operator==(const Row&, const Row&) = default;
    };
    // Project one document layer onto its retained timeline row.
    void update_layer(Row&, const iiSharedCanvas::Document&, const iiSharedCanvas::Layer&,
                      iiSharedCanvas::FrameIndex, bool force_pixels, bool update_keys);
    // Project borrowed group metadata or toggle only the view's disclosure.
    void update_group(Row&, const iiSharedCanvas::LayerGroup&);
    void toggle_group(std::size_t slot);
    void paint(bool update_rows = true);
    void paint_row(std::size_t);
    void paint_rows(const std::vector<std::size_t>&);
    // Rebuild the window-local projection while retaining document row owners.
    void update_visible_rows();
    void cancel_rename();
    void commit_rename();
    ii::core::Result<bool> input(const ii::gui::WidgetInput&, bool ruler);
    std::shared_ptr<congregation::ui::EditorBackend> vm_;
    std::filesystem::path assets_;
    std::vector<Row> rows_;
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
    std::optional<ii::runtime::Clock::time_point> last_frame_;
};
} // namespace congregation::native

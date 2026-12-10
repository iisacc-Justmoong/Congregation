#pragma once
#include "Timeline/TimelineView.h"
#include "Shared/OwnedWidgetStyle.h"
#include "Workspace/InspectorSegments.h"
#include "Workspace/InspectorRailState.h"
#include "Workspace/InspectorPanelBackend.h"
#include "Workspace/GradientInspectorState.h"
#include "Assets/AssetLibraryState.h"
#include <array>
#include <optional>
namespace iiSharedCanvas
{
struct Document;
}
namespace congregation::native
{
class WorkspaceView final : public std::enable_shared_from_this<WorkspaceView>
{
  public:
    WorkspaceView(std::shared_ptr<congregation::ui::EditorBackend>, std::filesystem::path);
    void build(ii::gui::WidgetBuilder&, ii::gui::Widget);
    void refresh_document(const iiSharedCanvas::Document&, const std::string&);
    void refresh_frame(const iiSharedCanvas::Document&, int);
    void apply_document_change(const iiSharedCanvas::Document&, const std::string&, const DocumentChange&);
    void select_layer(const std::string&);
    // Forward a borrowed selection snapshot to the owner-thread timeline.
    void select_layers(const std::string&, std::vector<std::string>);
    // Delegate a user request to the mounted timeline without owning a name.
    bool begin_layer_rename();

  private:
    void canvas(ii::gui::WidgetBuilder&, ii::gui::Widget);
    void inspector(ii::gui::WidgetBuilder&, ii::gui::Widget);
    void refresh_assets();
    // Mount asset rows only while their inspector is visible; state is retained separately.
    void mount_asset_inspector();
    // Restore a source's viewport after its directory content is measured.
    void select_asset_source(int);
    void mount_designed_inspector(std::size_t);
    std::shared_ptr<congregation::ui::EditorBackend> vm_;
    std::filesystem::path assets_;
    std::shared_ptr<TimelineView> timeline_;
    std::shared_ptr<ii::gui::BindingScope> bindings_ = std::make_shared<ii::gui::BindingScope>();
    std::shared_ptr<AssetLibraryState> asset_library_state_ = std::make_shared<AssetLibraryState>();
    std::shared_ptr<ui::InspectorPanelState> inspector_state_ = std::make_shared<ui::InspectorPanelState>();
    std::shared_ptr<const BrushStudyPreviews> brush_study_previews_;
    std::shared_ptr<ui::GradientInspectorState> gradient_inspector_state_;
    std::vector<ii::gui::Widget> option_panels_;
    std::shared_ptr<ui::InspectorRailState> inspector_rail_state_;
    std::array<bool, inspector_segments.size()> inspector_mounted_{};
    bool asset_inspector_mounted_ = false;
    std::optional<double> asset_restore_content_height_;
    // Track use of mounted design views so inactive widgets can be released.
    std::array<std::size_t, inspector_segments.size()> inspector_last_used_{};
    std::size_t inspector_use_clock_ = 0;
    std::optional<std::size_t> active_inspector_;
};
} // namespace congregation::native

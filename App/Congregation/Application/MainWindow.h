#pragma once
#include "MainView.generated.h"
#include "Shared/ScopedWidgetMount.h"
#include "Document/DocumentChange.h"
#include <filesystem>
#include <vector>
namespace iiSharedCanvas
{
struct Document;
}
namespace congregation::native
{
class WorkspaceView;
// LVUI owns the ApplicationWindow/options and scoped backend. The workspace
// composes LVUI-owned native widgets in that same generation and Core event loop.
class MainWindow final
{
  public:
    using Scope = lvui_generated::MainView::Scope;
    static ii::gui::HostOptions options() { return lvui_generated::MainView::options(); }
    // Builds the same scoped content used by attach, without creating an OS window.
    ii::core::Result<void> build_content(ii::gui::WidgetBuilder&, ii::gui::Widget parent,
                                        const std::function<void(Scope&)>& configure = {});
    ii::core::Result<void> attach(ii::gui::Host&,
                                  const std::function<void(Scope&)>& configure = {});
    ii::core::Result<void> detach(ii::gui::Host&);
    [[nodiscard]] ScopedWidgetMount widgets() const { return {mount_, NativeSurfaceSlot::workspace}; }
    void set_assets(std::filesystem::path path) { asset_path_ = std::move(path); }
    void refresh_document(const iiSharedCanvas::Document&, const std::string& selected);
    void refresh_frame(const iiSharedCanvas::Document&, int frame);
    void apply_document_change(const iiSharedCanvas::Document&, const std::string&, const DocumentChange&);
    void select_layer(const std::string& selected);
    // Forward the complete session selection to the mounted workspace.
    // The caller owns the input; the workspace retains its own copy.
    void select_layers(const std::string& selected, std::vector<std::string> ids);
    // Forward a rename request only while the workspace remains mounted.
    bool begin_layer_rename();

  private:
    ii::gui::WidgetMount mount_;
    std::shared_ptr<Scope> scope_;
    std::shared_ptr<WorkspaceView> workspace_;
    std::filesystem::path asset_path_;
};
} // namespace congregation::native

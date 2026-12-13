#pragma once

#include "Assets/AssetLibraryState.h"
#include "Workspace/EditorBackend.h"
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {

// Declarative adapter for the source selector and independently retained trees.
class AssetLibraryBackend final {
    std::shared_ptr<native::AssetLibraryState> state_;
    std::shared_ptr<EditorBackend> editor_;
    std::function<void(int)> switch_source_;
  public:
    AssetLibraryBackend(std::shared_ptr<native::AssetLibraryState> state, std::shared_ptr<EditorBackend> editor,
                        std::function<void(int)> switch_source)
        : state_(std::move(state)), editor_(std::move(editor)), switch_source_(std::move(switch_source)),
          source(state_->source), rows(state_->rows) {}

    ii::core::Observable<int>& source;
    ii::core::Observable<std::vector<std::shared_ptr<native::AssetLibraryRow>>>& rows;
    const std::vector<std::string> sources{"iiActorObject", "Society"};

    // Provide the current application selection to an asset consumer.
    [[nodiscard]] std::shared_ptr<native::SelectedContentContext> selection_context() const { return editor_->selected_content; }

    // Select a source without resetting either source's expansion state.
    void select_source(int index) { if (switch_source_) switch_source_(index); }
    // Refresh the current source only.
    void refresh() { state_->refresh(); }
    // The Society source retains existing application actions for folder access.
    void choose_society() { editor_->send(Action::choose_asset_library); }
    void open_society() { editor_->send(Action::open_asset_library); }
};

} // namespace congregation::ui

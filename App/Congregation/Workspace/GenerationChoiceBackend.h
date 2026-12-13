#pragma once

#include "GenerationPanelState.h"
#include <iiGUI>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {

// Each mounted choice owns only its popup handles. The window owns the data
// and commands; all access and menu callbacks run on the window thread.
class GenerationChoiceBackend final {
    std::shared_ptr<GenerationPanelState> state_;
    bool model_;
    ii::gui::Widget menu_, anchor_;
  public:
    GenerationChoiceBackend(std::shared_ptr<GenerationPanelState> state, bool model)
        : state_(std::move(state)), model_(model),
          value(model ? state_->model : state_->operation),
          choices(model ? state_->model_choices : state_->operation_choices),
          available(state_->available), busy(state_->busy),
          accessibility_name(model ? "Selected model" : "Operation") {}

    ii::core::Observable<std::string>& value;
    ii::core::Observable<std::vector<std::shared_ptr<GenerationChoiceRow>>>& choices;
    ii::core::Observable<bool>& available;
    ii::core::Observable<bool>& busy;
    std::string accessibility_name;

    // The two widgets belong to the same mounted generation. Retiring that
    // generation invalidates the handles rather than retaining the view.
    void attach_menu(ii::gui::Widget menu, ii::gui::Widget anchor) {
        menu_ = std::move(menu);
        anchor_ = std::move(anchor);
    }

    // Opening a model menu requests a fresh asynchronous catalog; opening an
    // operation menu has no effect on the current selection. Reopening an
    // already open popup closes it without making a selection.
    void open_menu() {
        if (!available.get() || busy.get()) return;
        auto menu = menu_;
        auto anchor = anchor_;
        const auto current = menu.snapshot();
        if (!current) return;
        if (current->opened) { (void)menu.close_popup(); return; }
        if (model_) if (auto refresh = state_->refresh_models) refresh();
        const auto bounds = anchor.snapshot();
        if (bounds) (void)menu.open_for(anchor, 0, bounds->bounds.height);
    }

    // Close before publishing a selection: publishing may replace all menu
    // rows. A catalog page command asks to reopen the same anchored popup.
    void select(std::string key) {
        if (!available.get() || busy.get()) return;
        auto menu = menu_;
        auto anchor = anchor_;
        (void)menu.close_popup();
        if (model_) {
            const auto choose = state_->select_model;
            if (choose && choose(key)) {
                const auto bounds = anchor.snapshot();
                if (bounds) (void)menu.open_for(anchor, 0, bounds->bounds.height);
            }
            return;
        }
        if (key != "image" && key != "inpaint") return;
        const bool inpaint = key == "inpaint";
        state_->inpaint.set(inpaint);
        state_->operation.set(inpaint ? "Inpaint selection" : "Text to image");
    }

};
} // namespace congregation::ui

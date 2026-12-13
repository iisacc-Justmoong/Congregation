#include <Workspace/GenerationChoiceView.h>
#include <Workspace/InspectorPanelBackend.h>
#include "InspectorPanelView.generated.h"
#include <iiGUI/WidgetState.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
template<class T> T take(ii::core::Result<T> result) {
    if (!result) {
        if (result.error().cause) std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
    return std::move(*result);
}
void good(ii::core::Result<void> result) {
    if (!result) {
        if (result.error().cause) std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
using Tree = ii::gui::detail::WidgetState;
ii::gui::Widget find(const std::shared_ptr<Tree>& tree, std::string_view suffix,
                     std::string_view text = {}) {
    const auto nodes = take(tree->snapshots());
    const auto found = std::ranges::find_if(nodes, [&](const auto& node) {
        return node.id.ends_with(suffix) && (text.empty() || node.text == text || node.accessibility_name == text);
    });
    if (found == nodes.end()) throw std::runtime_error("Generation menu widget missing: " + std::string(suffix));
    return take(tree->find(found->id));
}
std::shared_ptr<Tree> mount(const std::shared_ptr<congregation::ui::GenerationPanelState>& state, bool model) {
    auto tree = std::make_shared<Tree>([](ii::runtime::Task task) { task(); });
    const auto source = congregation::ui::generation_choice_source(state, model);
    good(tree->construct([&](ii::gui::WidgetBuilder& builder) { return source->build(builder); }));
    good(tree->activate_paint_view());
    (void)take(tree->drawing_snapshot({600, 600}));
    return tree;
}
}

// Exercise real LVUI popup assembly and owner-thread publication without
// opening an app window, reading Society files or loading a generation model.
int main() {
    using namespace congregation::ui;
    auto state = std::make_shared<GenerationPanelState>();
    state->available.set(true);
    auto operation = mount(state, false);
    auto button = find(operation, "/generation-choice-button");
    auto menu = find(operation, "/generation-choice-menu");
    good(button.activate());
    require(take(menu.snapshot()).opened && !state->inpaint.get(), "Opening Operation changed the current operation");
    good(menu.close_popup());
    require(!state->inpaint.get(), "Dismissing Operation changed the current operation");
    good(button.activate());
    good(find(operation, "/generation-choice-entry", "Inpaint selection").activate());
    require(state->inpaint.get() && state->operation.get() == "Inpaint selection" && !take(menu.snapshot()).opened,
            "Selecting Inpaint did not update and close Operation");
    state->busy.set(true);
    good(button.activate());
    require(!take(menu.snapshot()).opened && state->inpaint.get(), "A busy job allowed an operation change");
    operation->close();

    state->busy.set(false);
    int refreshes = 0;
    std::string selected;
    state->refresh_models = [&] {
        ++refreshes;
        state->model_choices.set({std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"loading", "Loading Society models…", false})});
    };
    state->select_model = [&](const std::string& key) { selected = key; return false; };
    auto models = mount(state, true);
    button = find(models, "/generation-choice-button");
    menu = find(models, "/generation-choice-menu");
    good(button.activate());
    require(refreshes == 1 && take(menu.snapshot()).opened && selected.empty(), "Model menu did not open while loading");
    state->model_choices.set({std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"7:0", "Images/model.safetensors", true})});
    (void)take(models->drawing_snapshot({600, 600}));
    require(take(menu.snapshot()).opened, "Catalog publication closed the open model menu");
    good(find(models, "/generation-choice-entry", "Images/model.safetensors").activate());
    require(selected == "7:0" && !take(menu.snapshot()).opened, "A Society model choice was not delivered");
    state->refresh_models = [&] {
        ++refreshes;
        state->model_choices.set({std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"page:next", "More models…", true})});
    };
    state->select_model = [&](const std::string& key) {
        if (key == "page:next") {
            state->model_choices.set({std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"7:64", "Images/next.safetensors", true})});
            return true;
        }
        selected = key;
        return false;
    };
    good(button.activate());
    require(refreshes == 2, "Reopening the model menu did not refresh Society models");
    good(find(models, "/generation-choice-entry", "More models…").activate());
    require(take(menu.snapshot()).opened, "Navigating a model page closed the menu");
    good(find(models, "/generation-choice-entry", "Images/next.safetensors").activate());
    require(selected == "7:64" && !take(menu.snapshot()).opened, "A later model page was not selectable");
    models->close();

    // Mount the actual repeated Generation rows, including both NativeView
    // sources, so a passing standalone popup cannot hide an integration error.
    auto panel_state = std::make_shared<InspectorPanelState>(state);
    panel_state->generation_operation_source.set(generation_choice_source(state, false));
    panel_state->generation_model_source.set(generation_choice_source(state, true));
    state->refresh_models = [&] {
        ++refreshes;
        state->model_choices.set({std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"catalog:1", "Society model", true})});
    };
    state->select_model = [&](const std::string& key) { selected = key; return false; };
    auto inspector = std::make_shared<Tree>([](ii::runtime::Task task) { task(); });
    std::shared_ptr<lvui_generated::InspectorPanelView::Scope> scope;
    const auto factories = lvui::native::BackendFactories{}.with<InspectorPanelBackend>(
        [panel_state] { return InspectorPanelBackend(congregation::native::inspector_generation, panel_state); });
    good(inspector->construct([&](ii::gui::WidgetBuilder& builder) {
        return lvui_generated::InspectorPanelView::build(builder, {}, {}, &scope, factories);
    }));
    good(inspector->activate_paint_view());
    (void)take(inspector->drawing_snapshot({600, 1000}));
    good(find(inspector, "/generation-choice-button", "Operation").activate());
    good(find(inspector, "/generation-choice-entry", "Text to image").activate());
    require(!state->inpaint.get(), "The mounted inspector did not select the chosen operation");
    good(find(inspector, "/generation-choice-button", "Selected model").activate());
    good(find(inspector, "/generation-choice-entry", "Society model").activate());
    require(selected == "catalog:1", "The mounted inspector did not deliver its Society model choice");
    good(find(inspector, "/generation-video").activate());
    require(state->video.get(), "The mounted inspector did not switch to Video");
    good(find(inspector, "/generation-choice-button", "Selected model").activate());
    good(find(inspector, "/generation-choice-entry", "Society model").activate());
    require(selected == "catalog:1", "The Video inspector did not retain its model menu");
    inspector->close();
}

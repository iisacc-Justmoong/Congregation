#include <Workspace/InspectorPanelBackend.h>
#include <algorithm>
#include <stdexcept>

using namespace congregation::ui;
namespace { void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); } }
int main() {
    auto generation = std::make_shared<GenerationPanelState>();
    auto shared = std::make_shared<InspectorPanelState>(generation);
    InspectorPanelBackend panel(1, shared);
    int modes = 0, generated = 0, cancelled = 0;
    generation->mode_changed = [&](bool) { ++modes; };
    generation->generate = [&] { ++generated; };
    generation->cancel = [&] { ++cancelled; };
    panel.set_prompt("a forest"); panel.set_generation_width("768");
    panel.run_generation();
    require(generated == 1 && generation->prompt.get() == "a forest" &&
            generation->width.get() == "768", "Panel commands or shared input were lost");
    generation->busy.set(true); panel.select_video(); panel.run_generation();
    require(!generation->video.get() && modes == 0 && cancelled == 1, "A busy job was changed or not cancelled");
    generation->busy.set(false); panel.select_video();
    const auto& rows = panel.rows.get();
    require(generation->video.get() && modes == 1 && std::ranges::any_of(rows, [](const auto& row) {
        return row->generation_control == "generation_model";
    }) && std::ranges::any_of(rows, [](const auto& row) {
        return row->generation_control == "generation_run";
    }), "Video model or execution controls were not wired");
}

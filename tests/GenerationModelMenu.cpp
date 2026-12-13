#include <Workspace/GenerationModelMenu.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}

// Catalog filtering, page reachability and stale identities are pure owner
// decisions: the test does not inspect actual models or access Society.
int main() {
    using namespace congregation;
    std::vector<native::GenerationModel> models;
    for (int i = 0; i < 140; ++i) {
        native::GenerationModel entry;
        entry.relative = "Image/" + std::to_string(i) + ".safetensors";
        entry.image = true;
        models.push_back(std::move(entry));
    }
    native::GenerationModel video;
    video.relative = "Video/model.gguf";
    video.video = true;
    models.push_back(std::move(video));
    const auto first = ui::generation_model_menu(models, false, 0, 9, 1);
    require(first.pages == 3 && first.page == 0 && first.rows.size() == 66 &&
            first.rows[64]->key == "page:next" && !first.rows.back()->enabled,
            "First page or partial-catalog state is incorrect");
    const auto last = ui::generation_model_menu(models, false, 99, 9, 0);
    require(last.page == 2 && last.rows.front()->key == "page:previous" && last.rows.size() == 13,
            "Later compatible models are not reachable");
    const auto movie = ui::generation_model_menu(models, true, 0, 9, 0);
    require(movie.pages == 1 && movie.rows.size() == 1 && movie.rows[0]->label == "Video/model.gguf" &&
            ui::generation_model_menu_index(movie.rows[0]->key, 9, models.size()) == 140,
            "Video model filtering or identity is incorrect");
    require(!ui::generation_model_menu_index(movie.rows[0]->key, 10, models.size()) &&
            !ui::generation_model_menu_index("model:9:140x", 9, models.size()) &&
            !ui::generation_model_menu_index("model:9:141", 9, models.size()),
            "A stale or invalid model identity was accepted");
    const auto empty = ui::generation_model_menu({}, true, 0, 11, 0);
    require(empty.rows.size() == 1 && !empty.rows[0]->enabled && empty.pages == 0,
            "An empty Society catalog did not produce a disabled message");
}

#pragma once

#include "GenerationChoiceRow.h"
#include <iiSDKCore>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace congregation::ui {
// Window-owned presentation data and explicitly injected commands. The view
// neither owns a document nor obtains access to Society or inference itself.
// The owner serializes callbacks and observable updates on its UI thread.
struct GenerationPanelState final {
    ii::core::Observable<std::string> prompt{""}, negative_prompt{""};
    ii::core::Observable<bool> video{false};
    ii::core::Observable<std::string> model{"Choose a Society model"}, operation{"Text to image"}, status{"Choose a Society model"};
    ii::core::Observable<std::string> width{""}, height{""}, steps{""}, guidance{""}, seed{""}, duration{""}, fps{""}, strength{""};
    ii::core::Observable<bool> available{false}, busy{false}, inpaint{false};
    ii::core::Observable<std::vector<std::shared_ptr<GenerationChoiceRow>>> operation_choices{
        std::vector<std::shared_ptr<GenerationChoiceRow>>{
            std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"image", "Text to image", true}),
            std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"inpaint", "Inpaint selection", true})}};
    ii::core::Observable<std::vector<std::shared_ptr<GenerationChoiceRow>>> model_choices{
        std::vector<std::shared_ptr<GenerationChoiceRow>>{
            std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{"initial", "Open to load Society models", false})}};
    // The window owns catalog and inference authority. A model selection
    // returns true only for a page-navigation command that must reopen a menu.
    std::function<void()> refresh_models, generate, cancel;
    std::function<bool(const std::string&)> select_model;
    std::function<void(bool)> mode_changed;
};
}

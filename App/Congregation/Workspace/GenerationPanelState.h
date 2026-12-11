#pragma once

#include <iiSDKCore>
#include <functional>
#include <string>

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
    std::function<void()> choose_model, generate, cancel;
};
}

#pragma once

#include "Workspace/EditorBackend.h"
#include <iiGUI/Image.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace congregation::ui {

// Exposes existing canvas navigation commands to the declarative inspector.
// The overview is explicitly a Figma example, not a live canvas thumbnail.
class NavigatorInspectorBackend final {
    std::shared_ptr<EditorBackend> model_;
public:
    NavigatorInspectorBackend(std::shared_ptr<EditorBackend> model, ii::gui::WidgetColor background,
                              ii::gui::WidgetColor document, ii::gui::WidgetColor outline)
        : model_(std::move(model)), zoom(model_->zoom), preview(make_sample(background, document, outline)) {}
    ii::core::Observable<std::string>& zoom;
    ii::core::Observable<std::shared_ptr<const ii::gui::RasterImage>> preview;

    // Provide the application selection to a navigation consumer on demand.
    [[nodiscard]] std::shared_ptr<native::SelectedContentContext> selection_context() const { return model_->selected_content; }

    // Forward the same fit action as the canvas footer.
    void fit() { model_->fit(); }
    // Use the established workspace reset command.
    void reset() { if (model_->command) model_->command("reset-view"); }

    // Compose the designed example with LVUI colors in encoded sRGB.
    [[nodiscard]] static std::shared_ptr<const ii::gui::RasterImage> make_sample(
        ii::gui::WidgetColor background, ii::gui::WidgetColor document, ii::gui::WidgetColor outline) {
        constexpr std::uint32_t width=336, height=160;
        auto byte=[](double value) { return std::uint8_t(std::lround(std::clamp(value, 0.0, 1.0)*255)); };
        auto over=[](ii::gui::WidgetColor foreground, ii::gui::WidgetColor base) {
            const auto a=std::clamp(foreground.alpha, 0.0, 1.0);
            return ii::gui::WidgetColor{foreground.red*a+base.red*(1-a), foreground.green*a+base.green*(1-a),
                                        foreground.blue*a+base.blue*(1-a), 1};
        };
        std::vector<std::uint8_t> rgba(width*height*4);
        for (std::uint32_t y=0; y<height; ++y) for (std::uint32_t x=0; x<width; ++x) {
            auto color=background;
            if (x>=48 && x<288 && y>=22 && y<138) color=over(document, color);
            if (x>=105 && x<231 && y>=45 && y<113 && (x<107 || x>=229 || y<47 || y>=111)) color=over(outline, color);
            const auto i=(y*width+x)*4;
            rgba[i]=byte(color.red); rgba[i+1]=byte(color.green); rgba[i+2]=byte(color.blue); rgba[i+3]=byte(color.alpha);
        }
        auto image=ii::gui::rgba_image(width,height,std::move(rgba));
        return image ? *image : nullptr;
    }
};
} // namespace congregation::ui

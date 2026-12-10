#include "CanvasView.h"
#include "Shared/EditorLayout.h"
#include <cmath>

namespace congregation::native {
// Apply detached bounds supplied by the application orchestrator. This method
// changes only owner-thread view state; no renderer or query is retained.
bool CanvasView::fit_layer(iiSharedCanvas::CanvasRegion content)
{
    if (!std::isfinite(viewport_.width) || !std::isfinite(viewport_.height) ||
        viewport_.width <= 0 || viewport_.height <= 0 ||
        content.extent.width <= 0 || content.extent.height <= 0)
        return false;
    const double factor = horizontal_scale() / viewport_.scale;
    const auto fit = editor::fit(viewport_.width, viewport_.height,
                                 content.extent.width * factor, content.extent.height);
    if (!std::isfinite(fit.scale) || fit.scale <= 0) return false;
    fitted_ = false;
    viewport_.scale = fit.scale;
    viewport_.x = fit.x - content.origin.x * horizontal_scale();
    viewport_.y = fit.y - content.origin.y * fit.scale;
    render();
    return true;
}
} // namespace congregation::native

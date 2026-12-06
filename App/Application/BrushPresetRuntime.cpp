#include "BrushPresetRuntime.h"
#include "Tools/BrushLimits.h"
#include <Brush/BrushResolve.h>
#include <exception>
#include <utility>

namespace congregation::native {
std::expected<BrushState, std::string>
apply_sampled_brush_tip(const BrushState& current, const BrushPreset& preset) {
    try {
        const auto& tip = preset.tip;
        if (tip.width <= 0 || tip.height <= 0 || tip.width > static_cast<int>(sampled_brush_tip_maximum) || tip.height > static_cast<int>(sampled_brush_tip_maximum) ||
            std::size_t(tip.width) * std::size_t(tip.height) != tip.mask.size() ||
            !preset.tipSequence.tips.empty())
            return std::unexpected("The sampled brush tip is invalid");
        auto resolved = resolveBrushPreset(preset);
        if (!resolved.brush) return std::unexpected("The sampled brush settings are invalid");
        // Only transfer tip geometry. The current tool remains the authority
        // for its color, material, dynamics, pressure and other stroke options.
        BrushState result = current;
        auto& target = result.rasterizer;
        auto& source = resolved.brush->rasterizer;
        target.brushWidth = source.brushWidth;
        target.brushHeight = source.brushHeight;
        target.brushAlpha = std::move(source.brushAlpha);
        target.shape = source.shape;
        target.tipSequence = std::move(source.tipSequence);
        target.normalizeTipSize = source.normalizeTipSize;
        target.proceduralTip = source.proceduralTip;
        return result;
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

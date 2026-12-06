#include "SelectionAffineTransform.h"
#include <Transform/RasterTransformOperations.h>
#include <cstdint>

namespace congregation::native {
std::expected<iiSharedCanvas::RasterMask, std::string>
transform_canvas_selection(const iiSharedCanvas::RasterMask& source,
                           const iiSharedCanvas::CanvasAffinePlan& plan)
{
    const auto& before = plan.source;
    const auto& after = plan.target;
    constexpr std::uint64_t limit = 64ULL * 1024 * 1024;
    if (source.extent != before.extent || before.extent.width <= 0 || before.extent.height <= 0 ||
        after.extent.width <= 0 || after.extent.height <= 0 ||
        std::uint64_t(before.extent.width) * before.extent.height > limit ||
        std::uint64_t(after.extent.width) * after.extent.height > limit ||
        source.alpha.size() != std::size_t(before.extent.width) * before.extent.height)
        return std::unexpected("Selection exceeds the orientation work budget or no longer matches the canvas");
    const auto& t = plan.transform;
    RasterTransformMapping mapping;
    mapping.matrix = {t.m11, t.m21, t.translationX, t.m12, t.m22, t.translationY, 0, 0, 1};
    RasterSelectionData input{{{before.origin.x, before.origin.y}, before.extent.width, before.extent.height}, source.alpha};
    auto result = SelectionTransformSession{}.execute(input, mapping,
        {{after.origin.x, after.origin.y}, after.extent.width, after.extent.height}, TransformInterpolation::Nearest);
    if (!result) return std::unexpected("Selection cannot be transformed within its bounds");
    return iiSharedCanvas::RasterMask{after.extent, std::move(result->alpha)};
}
} // namespace congregation::native

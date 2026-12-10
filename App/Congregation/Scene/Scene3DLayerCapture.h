#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// An owned, revision-bound plan for replacing a contiguous sibling stack's
// presentation with one prepared scene. Original layers are retained hidden, so
// their content, effects, masks, identities and links remain recoverable.
struct Scene3DLayerCapturePlan final {
    std::vector<std::string> layers;
    std::string active,group;
    std::optional<std::string> artboard;
    iiSharedCanvas::CanvasRegion region;
    std::size_t insertion_index=0;
};

// Inspect only caller-owned values. A stack needing the backdrop or animation
// is rejected because collapsing it into one texture would change its meaning.
// The caller controls the maximum layers, pixels and work; no data is changed.
[[nodiscard]] std::expected<Scene3DLayerCapturePlan,std::string> plan_scene_3d_layer_capture(
    const iiSharedCanvas::Document&,std::span<const std::string> selected,std::string_view active,
    iiSharedCanvas::CanvasRegion region,std::size_t maximum_layers,std::size_t maximum_pixels,
    std::uint64_t maximum_work);

// Render just the selected layers over transparency at native canvas scale.
// Parent groups remain outside the texture and will continue to compose the
// result; all dependencies are borrowed until this synchronous call returns.
[[nodiscard]] std::expected<::RasterLayer,std::string> capture_scene_3d_layer_composite(
    const iiSharedCanvas::Document&,iiSharedCanvas::FrameIndex,const Scene3DLayerCapturePlan&);
} // namespace congregation::native

#pragma once
#include "Scene3DLayerCapture.h"
#include <iiSharedCanvas>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// An owned, top-to-bottom texture and same-size silhouette. The source
// document and its transient selection remain independent of the result.
struct Scene3DExtrusionInput final {::RasterLayer pixels;std::vector<std::uint8_t> silhouette;};
// Capture an ordinary static raster in its local coordinates. A supplied
// selection is sampled through the layer transform; without a selection the
// layer's entire source alpha is used. Inputs are borrowed only for this call.
[[nodiscard]] std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_layer(
    const iiSharedCanvas::Document&,std::string_view,iiSharedCanvas::FrameIndex,
    const iiSharedCanvas::RasterMask*,const iiSharedCanvas::TiledMask*,std::size_t maximum_pixels);
// Capture a rendered static layer in canvas coordinates, including its own
// masks and effects. Parent compositing remains outside the generated scene;
// the caller retains the source layer when publishing that scene.
[[nodiscard]] std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_composite(
    const iiSharedCanvas::Document&,iiSharedCanvas::FrameIndex,const Scene3DLayerCapturePlan&,
    const iiSharedCanvas::RasterMask*,const iiSharedCanvas::TiledMask*,std::size_t maximum_pixels);
// A selection or filled, closed work path creates a new scene within the
// explicitly supplied canvas region. The caller chooses the foreground color,
// pixel/work limits and eventual publication; no live document is modified.
[[nodiscard]] std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_selection(
    const iiSharedCanvas::Document&,iiSharedCanvas::CanvasRegion,const iiSharedCanvas::RasterMask*,
    const iiSharedCanvas::TiledMask*,std::uint32_t argb,std::size_t maximum_pixels);
[[nodiscard]] std::expected<Scene3DExtrusionInput,std::string> capture_scene_3d_extrusion_path(
    const iiSharedCanvas::Document&,iiSharedCanvas::CanvasRegion,std::uint32_t argb,
    std::size_t maximum_pixels,std::size_t maximum_work);
} // namespace congregation::native

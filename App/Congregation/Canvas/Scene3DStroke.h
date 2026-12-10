#pragma once
#include <iiSharedCanvas>
#include <Stroke/StrokePoint.h>
#include <Transform/Transform.h>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace congregation::native {
// One heap-stable detached bitmap editor owns a brush gesture. Its document,
// selection snapshots and source archive are values or immutable shared data;
// no pointer to the live artwork survives creation. The owner serializes all
// calls and publishes the returned pixels only after checking its revision.
struct Scene3DStroke final {
    iiSharedCanvas::Document scratch;
    iiSharedCanvas::BitmapEditor editor;
    ::AffineTransform transform;
    iiSharedCanvas::CanvasRegion domain,clip;
    std::shared_ptr<const iiSharedCanvas::RasterMask> selection;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled_selection;
    std::shared_ptr<const std::vector<std::uint8_t>> archive;
    std::string layer,asset;
    iiSharedCanvas::FrameIndex frame=0;
    bool erase=false;
};
// Create and begin a private stroke against a visible, independently owned 3D
// layer. The borrowed document is accessed only for this call; explicit pixel
// limits include the transparent scratch and reject oversized dimensions.
[[nodiscard]] std::expected<std::unique_ptr<Scene3DStroke>,std::string> begin_scene_3d_stroke(
    const iiSharedCanvas::Document&,std::string_view,iiSharedCanvas::FrameIndex,
    std::shared_ptr<const iiSharedCanvas::RasterMask>,std::shared_ptr<const iiSharedCanvas::TiledMask>,
    ::StrokePoint,iiSharedCanvas::BitmapBrush,std::size_t maximum_pixels);
// Advance or finish using document-space input. Rejection never edits the live
// document; the owner may discard the entire session after any error.
[[nodiscard]] std::expected<void,std::string> advance_scene_3d_stroke(Scene3DStroke&,::StrokePoint,bool finish);
// Snapshot current authored coverage for a live preview. The stroke may still
// be active; selection and clipping use the same rules as final publication.
[[nodiscard]] std::expected<::RasterLayer,std::string> snapshot_scene_3d_stroke(const Scene3DStroke&);
// Copy the finished stroke and apply the captured selection and canvas clip in
// document space. Inputs remain owned by the session and no history is changed.
[[nodiscard]] std::expected<::RasterLayer,std::string> finish_scene_3d_stroke(const Scene3DStroke&);
} // namespace congregation::native

#pragma once
#include "Scene3DPolicy.h"
#include <iiSharedCanvas>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// An owner-thread snapshot holds only the selected 3D layer, its mask assets,
// the relevant artboard and immutable group tree. The worker cannot mutate or
// retain the live document. The archive shares immutable document-owned bytes.
struct Scene3DPaintableSnapshot final {
    iiSharedCanvas::Document document;
    iiSharedCanvas::LayerGroupTree groups;
    std::shared_ptr<const std::vector<std::uint8_t>> archive;
    iiSharedCanvas::CanvasRegion domain,region;
    iiSharedCanvas::FrameIndex frame=0;
    std::string layer,asset;
    bool tiled=false;
};
struct Scene3DPaintableSelection final {
    std::optional<iiSharedCanvas::RasterMask> dense;
    std::optional<iiSharedCanvas::TiledMask> tiled;
};
// Snapshot creation is synchronous on the serialized document owner. All
// copied pixels, masks and output geometry must fit the caller's limits.
[[nodiscard]] std::expected<Scene3DPaintableSnapshot,std::string> snapshot_scene_3d_paintable(
    const iiSharedCanvas::Document&,std::string_view layer,iiSharedCanvas::FrameIndex,
    std::size_t maximum_pixels,std::size_t maximum_input_bytes);
// Decode only the supplied archive and calculate a detached selection. It uses
// the source camera and preview dimensions, respects masks, group visibility
// and artboard clipping, and never changes the document or current selection.
[[nodiscard]] std::expected<Scene3DPaintableSelection,std::string> prepare_scene_3d_paintable(
    Scene3DPaintableSnapshot,const Scene3DPolicy&,iiSharedCanvas::TiledMaskLimits,std::size_t maximum_pixels);
} // namespace congregation::native

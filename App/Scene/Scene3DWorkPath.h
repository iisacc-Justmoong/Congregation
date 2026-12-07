#pragma once
#include <Document/Document.h>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// Capture exactly one visible 3D layer over transparency, including its
// enabled masks and ancestor group masks. Region, frame and pixel allowance
// are explicit; the returned pixels have no retained document references.
// Backdrop-dependent clipping/Blend If cannot be represented independently
// and are rejected before any work path or document is modified.
[[nodiscard]] std::expected<::RasterLayer,std::string> capture_scene_3d_path_alpha(
    const iiSharedCanvas::Document&,std::string_view layer,iiSharedCanvas::FrameIndex frame,
    iiSharedCanvas::CanvasRegion,std::size_t maximum_pixels);
} // namespace congregation::native

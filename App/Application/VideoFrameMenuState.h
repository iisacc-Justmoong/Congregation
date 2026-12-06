#pragma once

#include <iiSharedCanvas>
#include <span>
#include <string>
#include <variant>

namespace congregation::native {
// A detached menu projection. It owns no document, callback, window or
// device; the caller serializes access to the borrowed immutable snapshot.
struct VideoFrameMenuState final {
    bool edit = false;
    bool remove = false;
};

// Check the same selected frame and locks that the editing owner will inspect
// again on dispatch. Both finite and sparse bitmap content are eligible;
// unsupported, hidden, stale or busy input is rejected without side effects.
[[nodiscard]] inline VideoFrameMenuState video_frame_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selection,
    iiSharedCanvas::FrameIndex frame, bool idle, bool group_selected, bool mask_selected)
{
    using namespace iiSharedCanvas;
    if (!idle || group_selected || mask_selected || selection.size()!=1 || frame>=document.timeline.frameCount)
        return {};
    const auto* layer=findLayer(document,selection.front());
    const auto* video=layer ? std::get_if<DynamicBitmapLayer>(layer) : nullptr;
    if (!video || !video->properties.frameRange || frame<video->properties.frameRange->firstFrame ||
        frame>video->properties.frameRange->lastFrame ||
        document.relations.locks.effective(document,selection.front())!=LayerLock::None)
        return {};
    const auto* asset=resolveAssetAt(document,*layer,frame);
    if (!asset || (!std::holds_alternative<RasterAsset>(*asset) &&
                   !std::holds_alternative<ChunkedRasterAsset>(*asset))) return {};
    return {true,video->properties.frameRange->firstFrame<video->properties.frameRange->lastFrame};
}
} // namespace congregation::native

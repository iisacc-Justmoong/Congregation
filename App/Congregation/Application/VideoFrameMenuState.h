#pragma once

#include <iiSharedCanvas>
#include <algorithm>
#include <span>
#include <string>
#include <variant>

namespace congregation::native {
// A detached menu projection. It owns no document, callback, window or
// device; the caller serializes access to the borrowed immutable snapshot.
struct VideoFrameMenuState final {
    bool edit = false;
    bool remove = false;
    bool restore = false;
    bool restore_all = false;
};

// Check the same selected frame and locks that the editing owner will inspect
// again on dispatch. Source videos and finite or sparse bitmaps are eligible;
// unsupported, hidden, stale or busy input is rejected without side effects.
[[nodiscard]] inline VideoFrameMenuState video_frame_menu_state(
    const iiSharedCanvas::Document& document, std::span<const std::string> selection,
    iiSharedCanvas::FrameIndex frame, bool idle, bool group_selected, bool mask_selected)
{
    using namespace iiSharedCanvas;
    if (!idle || group_selected || mask_selected || selection.size()!=1 || frame>=document.timeline.frameCount)
        return {};
    const auto* layer=findLayer(document,selection.front());
#if defined(CONGREGATION_VIDEO_SOURCE_FRAME_API) && CONGREGATION_VIDEO_SOURCE_FRAME_API
    if (const auto* source_video=layer ? std::get_if<VideoLayer>(layer) : nullptr) {
        const auto* source=std::get_if<StaticSource>(&source_video->source);
        const auto range=source_video->properties.frameRange.value_or(LayerFrameRange{0,document.timeline.frameCount-1});
        // Transparent mapped frames are still editable, so eligibility is
        // based on the owned source and exposure rather than sampled pixels.
        if (!source || !findVideoAsset(document,source->assetId) || frame<range.firstFrame || frame>range.lastFrame ||
            document.relations.locks.effective(document,selection.front())!=LayerLock::None)
            return {};
        const auto offset=frame-range.firstFrame;
        const bool edited=std::ranges::any_of(source_video->playback.editedFrames,
            [&](const auto& entry){return entry.offset==offset;});
        return {true,range.firstFrame<range.lastFrame,edited,!source_video->playback.editedFrames.empty()};
    }
#endif
    const auto* video=layer ? std::get_if<DynamicBitmapLayer>(layer) : nullptr;
    if (!video || !video->properties.frameRange || frame<video->properties.frameRange->firstFrame ||
        frame>video->properties.frameRange->lastFrame ||
        document.relations.locks.effective(document,selection.front())!=LayerLock::None)
        return {};
    const auto* asset=resolveAssetAt(document,*layer,frame);
    if (!asset || (!std::holds_alternative<RasterAsset>(*asset) &&
                   !std::holds_alternative<ChunkedRasterAsset>(*asset))) return {};
    bool restore=false,restore_all=false;
#if CONGREGATION_LAYER_SLICE_API
    const auto differs=[&](FrameIndex position) {
        const auto* original=dynamicVideoOriginalAt(*video,position);
        const auto* current=resolveAssetAt(document,*layer,position);
        return original && current && *original!=assetId(*current);
    };
    const auto range=*video->properties.frameRange;
    restore=differs(frame);restore_all=differs(range.firstFrame);
    if (!restore_all) for (const auto& original:video->originalFrames)
        if (original.offset<=range.lastFrame-range.firstFrame &&
            differs(FrameIndex(range.firstFrame+original.offset))) {restore_all=true;break;}
    if (!restore_all && !video->originalFrames.empty()) for (const auto& owner:document.frames) {
        if (owner.index<range.firstFrame || owner.index>range.lastFrame) continue;
        if (std::ranges::any_of(owner.keyframes,[&](const auto& key){return key.layerId==selection.front();}) && differs(owner.index)) {
            restore_all=true;break;
        }
    }
#endif
    return {true,video->properties.frameRange->firstFrame<video->properties.frameRange->lastFrame,restore,restore_all};
}
} // namespace congregation::native

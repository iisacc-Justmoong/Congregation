#include "VideoCachePolicy.h"
#include <Document/CanvasSampling.h>
#include <algorithm>
#include <cstdint>
#include <variant>

namespace congregation::native {
bool video_cache_frame(const iiSharedCanvas::Document& document, int frame) noexcept {
    if (frame < 0 || std::uint64_t(frame) >= document.timeline.frameCount) return false;
    // Linked documents own opaque native payloads and can contain video. A
    // conservative eviction avoids parsing or retaining another document.
    if (std::ranges::any_of(document.assets, [](const auto& asset) {
            return std::holds_alternative<iiSharedCanvas::LinkedCanvasAsset>(asset);
        })) return true;
    const auto index = static_cast<iiSharedCanvas::FrameIndex>(frame);
    return std::ranges::any_of(document.layers, [&](const auto& layer) {
        const auto* video = std::get_if<iiSharedCanvas::VideoLayer>(&layer);
        return video && iiSharedCanvas::videoFrameIndexAt(document, *video, index).has_value();
    });
}
}

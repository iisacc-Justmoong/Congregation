#pragma once
#include <iiSharedCanvas>

namespace congregation::native {
// Decide whether a rendered frame can include video. The caller owns the
// document, serializes access, and may use the result only for cache eviction.
// Negative frames are invalid; linked canvases are conservatively included.
[[nodiscard]] bool video_cache_frame(const iiSharedCanvas::Document& document, int frame) noexcept;
}

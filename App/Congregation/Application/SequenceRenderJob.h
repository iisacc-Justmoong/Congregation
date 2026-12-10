#pragma once
#include "SequenceRenderPolicy.h"
#include <expected>
#include <functional>
#include <string>

namespace congregation::native {
// A worker receives an isolated document snapshot and immutable policy from
// the window owner. The callback is only a cooperative cancellation query;
// the caller keeps all borrowed inputs alive until this synchronous call ends.
struct SequenceRenderRequest final {
    const iiSharedCanvas::Document& document;
    std::string sequence_id;
    std::uint64_t frame=0;
    SequenceRenderPolicy policy;
    std::function<bool()> cancelled;
    std::span<const SequenceCaptionBitmap> caption_bitmaps;
};

// Plan, decode and composite one frame without external I/O or document edits.
// Cancellation, unsupported content or exhausted limits produce no pixels;
// the window validates its document revision before presenting the result.
[[nodiscard]] std::expected<RasterLayer,std::string>
render_sequence_frame(const SequenceRenderRequest&);
} // namespace congregation::native

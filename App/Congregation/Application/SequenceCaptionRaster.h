#pragma once
#include "SequenceCaptionPolicy.h"
#include <Timeline/SequenceFrameCaptions.h>
#include <iiGUI/Text.h>
#include <functional>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// Both callbacks are explicitly supplied by the caller and invoked only
// synchronously. An adapter using native fonts must run on their UI owner.
struct SequenceCaptionTextBackend final {
    std::function<std::expected<ii::gui::TextMetrics,std::string>(ii::gui::TextRun)> measure;
    std::function<std::expected<ii::gui::TextBitmap,std::string>(ii::gui::TextRun)> paint;
};
// Construct the iiGUI adapter without touching native resources. The caller
// invokes it only on the native UI owner while its font environment is alive.
[[nodiscard]] SequenceCaptionTextBackend native_sequence_caption_text_backend();
// Rasterize selected caption snapshots on the native UI owner while its font
// environment is alive. All inputs are borrowed synchronously; the returned
// images own straight-alpha pixels and can safely be passed to a worker. The
// caller supplies finite item and pixel budgets and retains the policy.
[[nodiscard]] std::expected<std::vector<SequenceCaptionBitmap>,std::string>
rasterize_sequence_captions(const iiSharedCanvas::TimelineSequence&,std::uint64_t first_frame,
                            std::uint64_t last_frame,const SequenceCaptionPolicy*,
                            std::size_t maximum_items,std::size_t maximum_pixels,
                            const SequenceCaptionTextBackend&);

// Discover captions at the actual output frames of every reachable nested
// sequence, then rasterize each distinct cue in its own sequence extent. The
// input frames and document are borrowed only during this synchronous call;
// callers run it on the UI owner and pass the detached results to workers.
[[nodiscard]] std::expected<std::vector<SequenceCaptionBitmap>,std::string>
rasterize_sequence_frame_captions(const iiSharedCanvas::Document&,const std::string& sequence_id,
    std::span<const std::uint64_t> frames,const SequenceCaptionPolicy*,std::size_t maximum_items,
    std::size_t maximum_matches,std::uint64_t maximum_media_bytes,std::size_t maximum_pixels,
    const SequenceCaptionTextBackend&);
} // namespace congregation::native

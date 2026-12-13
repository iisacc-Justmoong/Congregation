#pragma once

#include <Video/VideoFrameDecoder.h>

namespace congregation::native {

// Application-owned composition of iiSharedCanvas and iiVisualCodec, adapted
// from iiSharedCanvas/example/VisualCodecVideoDecoder. It accepts square-pixel
// constant-rate document frames and normalizes canonical right-angle display
// matrices. Variable source timing is sampled at the selected frame rate.
class VideoDecoder final : public iiSharedCanvas::VideoFrameDecoder {
public:
    // Decode complete, bounded straight-ARGB frames for the document API.
    iiSharedCanvas::DecodedVideoResult decode(std::span<const std::uint8_t> encoded,
                                              const iiSharedCanvas::VideoDecodeRequest &request) override;
};

} // namespace congregation::native

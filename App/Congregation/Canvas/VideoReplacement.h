#pragma once
#include "Document/ImageSequencePlan.h"
#include <iiSharedCanvas>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace congregation::native {
// Each job owns its explicit file selection and budgets. The returned asset is
// detached; the caller controls document publication and any cancellation.
struct VideoReplacementRequest final {
    std::vector<std::filesystem::path> paths;
    iiSharedCanvas::FrameRate image_frame_rate;
    iiSharedCanvas::VideoDecodeRequest video;
    iiSharedCanvas::BitmapImportOptions images;
};
struct VideoReplacementResult final {
    iiSharedCanvas::VideoAsset asset;
    std::vector<std::string> warnings;
};
// Read only the named files and decode the entire bounded video or image
// sequence. Source ownership, histories and all GUI state remain external.
[[nodiscard]] std::expected<VideoReplacementResult,std::string>
prepare_video_replacement(VideoReplacementRequest);
} // namespace congregation::native

#pragma once

#include "Document/ImageSequencePlan.h"
#include <iiGUI>
#include <string>
#include <utility>
#include <vector>

namespace congregation::native {
// Describe the ordinary desktop open dialog as an owned value. The host opens
// it later; this function holds no window, callback, or filesystem authority.
// Multi-selection lets the caller explicitly choose image frames without a
// directory scan or a detailed editing interface.
[[nodiscard]] inline ii::gui::FileDialogOptions video_import_dialog_options(std::string initial_directory)
{
    std::vector<std::string> videos,images,combined;
    videos.reserve(video_extensions.size());images.reserve(image_sequence_extensions.size());
    combined.reserve(video_extensions.size()+image_sequence_extensions.size());
    for (const auto value : video_extensions) { videos.emplace_back(value);combined.emplace_back(value); }
    for (const auto value : image_sequence_extensions) { images.emplace_back(value);combined.emplace_back(value); }
    ii::gui::FileDialogOptions options;
    options.title="Choose a video or image frames";
    options.initial_directory=std::move(initial_directory);
    options.multiple=true;
    options.filters={{"Video or image frames",std::move(combined)},
                     {"Video files",std::move(videos)},{"Image frames",std::move(images)}};
    return options;
}
} // namespace congregation::native

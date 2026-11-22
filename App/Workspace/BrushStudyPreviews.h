#pragma once

#include <iiGUI/Image.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::native {

// The six immutable Figma study images are shared by the thirty study rows.
using BrushStudyPreviews = std::array<std::shared_ptr<const ii::gui::RasterImage>, 6>;

// Load optional bundled illustrations with a strict input size limit. A missing
// image stays empty; it never turns the corresponding study into a real preset.
inline BrushStudyPreviews load_brush_study_previews(const std::filesystem::path& resource_root) {
    BrushStudyPreviews images{};
    for (std::size_t i = 0; i < images.size(); ++i) {
        const auto path = resource_root / ("brush-study-" + std::to_string(i + 1) + ".png");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) continue;
        const auto length = file.tellg();
        if (length <= 0 || length > 1024 * 1024) continue;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) continue;
        auto decoded = ii::gui::png_image(bytes);
        if (decoded) images[i] = std::move(*decoded);
    }
    return images;
}

} // namespace congregation::native

#pragma once

#include "VideoExtensions.h"
#include <algorithm>
#include <array>
#include <expected>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {

// This immutable list is shared by selection validation and the native file
// chooser. A matching extension is not proof that its encoded bytes are valid.
inline constexpr std::array image_sequence_extensions{
    "png", "jpg", "jpeg", "bmp", "gif", "tga", "psd", "webp", "tif", "tiff", "qoi"};
inline constexpr std::size_t image_sequence_maximum_frames = 256;

enum class VideoImportSelectionKind { video, images };

// A plan owns paths supplied by the caller. It never opens, resolves, retains
// authority to, or discovers other filesystem entries; execution is external.
struct VideoImportSelection final {
    VideoImportSelectionKind kind;
    std::vector<std::filesystem::path> paths;
};

// Convert only an already supplied path to deterministic UTF-8 bytes. Generic
// separators keep the comparison independent of native path separators.
[[nodiscard]] inline std::string image_sequence_path_text(const std::filesystem::path& value)
{
    const auto encoded=value.generic_u8string();
    return {reinterpret_cast<const char*>(encoded.data()),encoded.size()};
}

// Compare ASCII digit runs by magnitude without integer conversion or overflow.
// Equal values prefer the shorter digit run; all other bytes compare unsigned.
// This pure ordering borrows inputs only for the duration of the call.
[[nodiscard]] inline int image_sequence_natural_compare(std::string_view a,std::string_view b) noexcept
{
    std::size_t i=0,j=0;
    const auto digit=[](unsigned char c) { return c>='0' && c<='9'; };
    while (i<a.size() && j<b.size()) {
        if (digit(static_cast<unsigned char>(a[i])) && digit(static_cast<unsigned char>(b[j]))) {
            const auto start_a=i,start_b=j;
            while (i<a.size() && digit(static_cast<unsigned char>(a[i]))) ++i;
            while (j<b.size() && digit(static_cast<unsigned char>(b[j]))) ++j;
            auto significant_a=start_a,significant_b=start_b;
            while (significant_a+1<i && a[significant_a]=='0') ++significant_a;
            while (significant_b+1<j && b[significant_b]=='0') ++significant_b;
            const auto size_a=i-significant_a,size_b=j-significant_b;
            if (size_a!=size_b) return size_a<size_b ? -1 : 1;
            const auto order=a.substr(significant_a,size_a).compare(b.substr(significant_b,size_b));
            if (order) return order<0 ? -1 : 1;
            const auto run_a=i-start_a,run_b=j-start_b;
            if (run_a!=run_b) return run_a<run_b ? -1 : 1;
            continue;
        }
        const auto left=static_cast<unsigned char>(a[i++]),right=static_cast<unsigned char>(b[j++]);
        if (left!=right) return left<right ? -1 : 1;
    }
    return i==a.size() && j==b.size() ? 0 : i==a.size() ? -1 : 1;
}

// Validate one case-insensitive ASCII image extension without inspecting data.
[[nodiscard]] inline bool image_sequence_extension(std::string_view extension) noexcept
{
    if (extension.empty() || extension.front()!='.') return false;
    extension.remove_prefix(1);
    for (std::string_view expected : image_sequence_extensions) {
        if (extension.size()!=expected.size()) continue;
        bool same=true;
        for (std::size_t i=0;i<expected.size();++i) {
            auto c=extension[i];
            if (c>='A' && c<='Z') c=char(c+('a'-'A'));
            if (c!=expected[i]) { same=false; break; }
        }
        if (same) return true;
    }
    return false;
}

// Classify and deterministically order an explicitly provided selection. No
// file or global resource is accessed. A mixed selection, duplicate lexical
// path, unsupported extension or excessive count returns an owned error and
// leaves the caller's paths unchanged. Callers serialize later file access.
[[nodiscard]] inline std::expected<VideoImportSelection,std::string> plan_video_import_selection(
    std::vector<std::filesystem::path> paths)
{
    if (paths.empty() || paths.size()>image_sequence_maximum_frames)
        return std::unexpected("Choose between one and 256 image files, or one video");
    std::set<std::filesystem::path> seen;
    bool images=false,video=false;
    for (const auto& path : paths) {
        const auto text=image_sequence_path_text(path);
        if (text.empty() || text.find('\0')!=std::string::npos || !seen.insert(path.lexically_normal()).second)
            return std::unexpected("Choose distinct, valid files");
        const auto extension=image_sequence_path_text(path.extension());
        if (supported_video_extension(extension)) video=true;
        else if (image_sequence_extension(extension)) images=true;
        else return std::unexpected("Choose a supported video or image sequence");
    }
    if (video && (images || paths.size()!=1)) return std::unexpected("Choose one video or only images");
    if (video) return VideoImportSelection{VideoImportSelectionKind::video,std::move(paths)};
    std::ranges::sort(paths,[](const auto& left,const auto& right) {
        const auto left_name=image_sequence_path_text(left.filename());
        const auto right_name=image_sequence_path_text(right.filename());
        const auto order=image_sequence_natural_compare(left_name,right_name);
        return order ? order<0 : image_sequence_path_text(left)<image_sequence_path_text(right);
    });
    return VideoImportSelection{VideoImportSelectionKind::images,std::move(paths)};
}
} // namespace congregation::native

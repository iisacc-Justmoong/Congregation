#pragma once
#include <array>
#include <string_view>

namespace congregation::native {
// The same extension inventory drives the chooser and the document boundary.
// It is immutable data; accepting an extension never implies valid content.
inline constexpr std::array video_extensions{"mp4","m4v","mov","mkv","webm","avi"};
// Query the linked document backend rather than inheriting build flags into
// application or agent consumers. No system codec or file is opened.
[[nodiscard]] bool video_import_supported() noexcept;
[[nodiscard]] constexpr bool supported_video_extension(std::string_view extension) noexcept {
    if (extension.empty() || extension.front()!='.') return false;
    extension.remove_prefix(1);
    for (const std::string_view expected : video_extensions) {
        if (extension.size()!=expected.size()) continue;
        bool same=true;
        for (std::size_t i=0;i<expected.size();++i) {
            const auto c=extension[i];
            if ((c>='A' && c<='Z' ? char(c+('a'-'A')) : c)!=expected[i]) { same=false; break; }
        }
        if (same) return true;
    }
    return false;
}
} // namespace congregation::native

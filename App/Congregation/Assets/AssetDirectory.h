#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace congregation::native {

// A single child entry. Symbolic links are deliberately excluded so that
// browsing an asset directory cannot escape its selected storage root.
struct AssetDirectoryEntry final {
    std::filesystem::path path;
    bool directory = false;
};

// A single-level directory result; an empty folder is distinct from an error.
struct AssetDirectoryResult final {
    std::vector<AssetDirectoryEntry> entries;
    std::string error;
};

// Read only the immediate children. Call this when a directory is expanded,
// rather than traversing the entire asset tree on the input or UI path.
inline AssetDirectoryResult asset_directory(const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    AssetDirectoryResult result;
    std::error_code ec;
    fs::directory_iterator it(path, fs::directory_options::none, ec), end;
    if (ec) { result.error = "Unable to open directory"; return result; }
    while (it != end) {
        const auto entry = *it;
        const auto name = entry.path().filename().string();
        const auto status = entry.symlink_status(ec);
        if (ec) { result.error = "Unable to inspect directory entry"; break; }
        if (!name.starts_with('.') && !fs::is_symlink(status) &&
            (fs::is_directory(status) || fs::is_regular_file(status)))
            result.entries.push_back({entry.path(), fs::is_directory(status)});
        it.increment(ec);
        if (ec) { result.error = "Unable to read directory"; break; }
    }
    std::ranges::sort(result.entries, [](const auto& a, const auto& b) {
        if (a.directory != b.directory) return a.directory > b.directory;
        return a.path.filename().native() < b.path.filename().native();
    });
    return result;
}

} // namespace congregation::native

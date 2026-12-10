#pragma once

#include "Assets/AssetDirectory.h"
#include <map>
#include <set>

namespace congregation::native {

// A visible asset row refers to a real entry beneath the selected root.
struct AssetTreeRow final {
    std::filesystem::path path;
    std::string name;
    std::size_t depth = 0;
    bool directory = false;
    bool expanded = false;
};

// Maintains expanded directories and reads their immediate contents on demand.
// Collapsing a directory never scans or discards unrelated directory state.
class AssetTree final {
  public:
    // Switch the storage root; repeated selection of the same root preserves state.
    void set_root(std::filesystem::path root) {
        root = root.lexically_normal();
        if (root == root_) return;
        root_ = std::move(root);
        directories_.clear();
        expanded_.clear();
        if (!root_.empty()) directories_.emplace(root_, asset_directory(root_));
    }

    // Refresh the root and the previously expanded directories from storage.
    void refresh() {
        for (auto& [path, contents] : directories_)
            if (path == root_ || expanded_.contains(path)) contents = asset_directory(path);
    }

    // Open or close a known visible directory. Files and unknown paths are rejected.
    bool toggle(const std::filesystem::path& path) {
        bool found = false;
        for (const auto& row : rows())
            if (row.path == path && row.directory) { found = true; break; }
        if (!found) return false;
        if (expanded_.erase(path)) return true;
        expanded_.insert(path);
        reload_open(path);
        return true;
    }

    // Return the visible rows in directory order, without reading the filesystem.
    [[nodiscard]] std::vector<AssetTreeRow> rows() const {
        std::vector<AssetTreeRow> result;
        append(root_, 0, result);
        return result;
    }

    // Report a root read failure separately from an empty directory.
    [[nodiscard]] std::string error() const {
        const auto i = directories_.find(root_);
        return i == directories_.end() ? std::string{} : i->second.error;
    }

  private:
    // Reopening a folder refreshes it and its still-expanded descendants, so
    // changes made while it was closed are visible without a full tree scan.
    void reload_open(const std::filesystem::path& path) {
        directories_[path] = asset_directory(path);
        for (const auto& entry : directories_.at(path).entries)
            if (entry.directory && expanded_.contains(entry.path)) reload_open(entry.path);
    }

    // Append only children of directories currently expanded by the user.
    void append(const std::filesystem::path& parent, std::size_t depth,
                std::vector<AssetTreeRow>& result) const {
        const auto i = directories_.find(parent);
        if (i == directories_.end()) return;
        for (const auto& entry : i->second.entries) {
            const bool open = entry.directory && expanded_.contains(entry.path);
            result.push_back({entry.path, entry.path.filename().string(), depth, entry.directory, open});
            if (open) append(entry.path, depth + 1, result);
        }
    }
    std::filesystem::path root_;
    std::map<std::filesystem::path, AssetDirectoryResult> directories_;
    std::set<std::filesystem::path> expanded_;
};

} // namespace congregation::native

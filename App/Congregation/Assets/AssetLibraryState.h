#pragma once

#include "Assets/AssetSources.h"
#include <iiSDKCore>
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::native {

// A single keyed row carries presentation and an optional activation action.
struct AssetLibraryRow final {
    std::string id, label, display, icon;
    bool enabled = true;
    std::function<void()> action;
    void activate() const { auto callback = enabled ? action : std::function<void()>{}; if (callback) callback(); }
};

// Owns per-source expansion state independently of the mounted LVUI view.
class AssetLibraryState final : public std::enable_shared_from_this<AssetLibraryState> {
  public:
    ii::core::Observable<int> source{0};
    ii::core::Observable<std::vector<std::shared_ptr<AssetLibraryRow>>> rows{std::vector<std::shared_ptr<AssetLibraryRow>>{}};
    std::function<void(const std::filesystem::path&)> insert_society_image;

    // Update one source's root without discarding the other source's tree.
    void set_actor_location(AssetLocation location) { set_location(AssetSource::actor, std::move(location)); }
    void set_society_location(AssetLocation location) { set_location(AssetSource::society, std::move(location)); }

    // The selector uses Figma order: iiActorObject first, Society second.
    void select_source(int index) {
        if (index < 0 || index > 1 || index == source.get()) return;
        source.set(index);
        rebuild();
    }

    // Store a viewport position per source; invalid positions cannot enter the state.
    void remember_scroll(double offset) {
        if (std::isfinite(offset) && offset >= 0) scroll_offsets_[static_cast<std::size_t>(source.get())] = offset;
    }
    // Retrieve the last viewport position for the selected source.
    [[nodiscard]] double remembered_scroll() const { return scroll_offsets_[static_cast<std::size_t>(source.get())]; }

    // Refresh only the current tree and its currently expanded folders.
    void refresh() { sources_.tree(current()).refresh(); rebuild(); }

  private:
    [[nodiscard]] AssetSource current() const { return source.get() == 0 ? AssetSource::actor : AssetSource::society; }
    void set_location(AssetSource which, AssetLocation location) {
        auto& current_location = which == AssetSource::actor ? actor_ : society_;
        const bool changed = current_location.root != location.root || current_location.error != location.error;
        current_location = std::move(location);
        sources_.tree(which).set_root(current_location.root);
        if (changed && which == current()) rebuild();
    }

    // Emit only visible rows; directory contents are loaded by AssetTree on expansion.
    void rebuild() {
        std::vector<std::shared_ptr<AssetLibraryRow>> next;
        const auto weak = weak_from_this();
        const auto which = current();
        const auto& location = which == AssetSource::actor ? actor_ : society_;
        const auto append = [&](std::string id, std::string label, std::size_t depth, bool directory,
                                bool expanded, bool enabled, std::string icon, std::function<void()> action,
                                bool plain = false) {
            const auto prefix = plain ? std::string{} :
                std::string(depth * 2, ' ') + (directory ? (expanded ? "▾ " : "▸ ") : "  ");
            next.push_back(std::make_shared<AssetLibraryRow>(AssetLibraryRow{
                std::move(id), label, prefix + label, std::move(icon), enabled, std::move(action)}));
        };
        if (!location.error.empty() || location.root.empty()) {
            append("source-error", location.error.empty() ? "Asset source unavailable" : location.error,
                   0, false, false, false, "fileTypestext", {});
            rows.set(std::move(next)); return;
        }
        if (which == AssetSource::actor) {
            append(actor_open_ ? "actor-open" : "actor-closed", "iiActorObject", 0, true, actor_open_, true,
                   "folder", [weak] { if (auto s = weak.lock()) { s->actor_open_ = !s->actor_open_; s->rebuild(); } }, true);
            if (!actor_open_) { rows.set(std::move(next)); return; }
            append(character_open_ ? "character-open" : "character-closed", "NSCharacter", 0, true, character_open_, true,
                   "folder", [weak] { if (auto s = weak.lock()) { s->character_open_ = !s->character_open_; s->rebuild(); } });
            if (!character_open_) { rows.set(std::move(next)); return; }
        }
        const auto tree_error = sources_.tree(which).error();
        if (!tree_error.empty()) append("tree-error", tree_error, 0, false, false, false, "fileTypestext", {});
        for (const auto& item : sources_.tree(which).rows()) {
            auto extension = item.path.extension().string();
            std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            const bool image = extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".webp";
            const bool enabled = item.directory || (which == AssetSource::society && image);
            const auto path = item.path;
            append((which == AssetSource::actor ? "actor:" : "society:") + path.string() + (item.expanded ? ":open" : ":closed"),
                   item.name, item.depth + (which == AssetSource::actor ? 2 : 0), item.directory, item.expanded,
                   enabled, item.directory ? "folder" : (image ? "fileTypesimage" : "fileTypestext"),
                   [weak, which, path, directory = item.directory] {
                       if (auto s = weak.lock()) {
                           if (directory) { if (s->sources_.tree(which).toggle(path)) s->rebuild(); }
                           else if (which == AssetSource::society && s->insert_society_image) s->insert_society_image(path);
                       }
                   });
        }
        rows.set(std::move(next));
    }
    std::array<double, 2> scroll_offsets_{};
    AssetSources sources_;
    AssetLocation actor_, society_;
    bool actor_open_ = true;
    bool character_open_ = true;
};

} // namespace congregation::native

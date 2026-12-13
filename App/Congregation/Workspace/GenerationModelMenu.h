#pragma once

#include "GenerationChoiceRow.h"
#include "Generation/SocietyModelCatalog.h"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::ui {

// A bounded page avoids exhausting the widget tree while keeping every
// compatible catalog entry reachable. Identities refer to the catalog
// revision, not to row positions in the currently mounted popup.
struct GenerationModelMenuPage final {
    std::size_t page = 0, pages = 0;
    std::vector<std::shared_ptr<GenerationChoiceRow>> rows;
};

[[nodiscard]] inline GenerationModelMenuPage generation_model_menu(
    std::span<const native::GenerationModel> models, bool video, std::size_t requested_page,
    std::uint64_t revision, std::size_t uninspectable) {
    constexpr std::size_t page_size = 64;
    std::vector<std::size_t> compatible;
    for (std::size_t i = 0; i < models.size(); ++i)
        if (video ? models[i].video : models[i].image) compatible.push_back(i);
    GenerationModelMenuPage result;
    result.pages = (compatible.size() + page_size - 1) / page_size;
    result.page = result.pages ? std::min(requested_page, result.pages - 1) : 0;
    const auto add = [&](std::string key, std::string label, bool enabled) {
        result.rows.push_back(std::make_shared<GenerationChoiceRow>(GenerationChoiceRow{
            std::move(key), std::move(label), enabled}));
    };
    if (result.page) add("page:previous", "Previous models…", true);
    const auto first = result.page * page_size;
    const auto last = std::min(first + page_size, compatible.size());
    for (auto i = first; i < last; ++i) {
        const auto index = compatible[i];
        const auto text = models[index].relative.generic_u8string();
        add("model:" + std::to_string(revision) + ":" + std::to_string(index),
            std::string(reinterpret_cast<const char*>(text.data()), text.size()), true);
    }
    if (compatible.empty()) add("empty", video ? "No video models in Society" : "No image models in Society", false);
    if (result.page + 1 < result.pages) add("page:next", "More models…", true);
    if (uninspectable) add("partial", "Some models could not be inspected", false);
    return result;
}

// A stale or malformed menu event cannot acquire a model from a newer scan.
[[nodiscard]] inline std::optional<std::size_t> generation_model_menu_index(
    std::string_view key, std::uint64_t revision, std::size_t count) {
    const auto prefix = "model:" + std::to_string(revision) + ":";
    if (!key.starts_with(prefix)) return std::nullopt;
    key.remove_prefix(prefix.size());
    std::size_t index = 0;
    const auto parsed = std::from_chars(key.data(), key.data() + key.size(), index);
    if (key.empty() || parsed.ec != std::errc{} || parsed.ptr != key.data() + key.size() || index >= count)
        return std::nullopt;
    return index;
}
} // namespace congregation::ui

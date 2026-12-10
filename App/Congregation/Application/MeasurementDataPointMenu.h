#pragma once

#include "MeasurementDataPoints.h"
#include <iiGUI>
#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// One bounded page and its navigation rows fit within the native menu budget.
inline constexpr std::size_t measurement_data_point_page_size = 4;
inline constexpr std::size_t measurement_data_point_dynamic_capacity = measurement_data_point_page_size + 2;

// Report unoccupied dynamic slots so other menu projections can reserve them.
// This query neither changes the tree nor borrows it after returning.
[[nodiscard]] inline std::optional<std::size_t>
measurement_data_point_reserved_capacity(const std::vector<ii::gui::AppMenuItem>& menus) {
    using ii::gui::AppMenuItem;
    const auto image=std::ranges::find(menus,"image",&AppMenuItem::id);
    if (image==menus.end()) return std::size_t{0};
    const auto analysis=std::ranges::find(image->children,"image-analysis",&AppMenuItem::id);
    if (analysis==image->children.end()) return std::size_t{0};
    const auto data=std::ranges::find(analysis->children,"image-analysis-data-points",&AppMenuItem::id);
    if (data==analysis->children.end()) return std::size_t{0};
    if (data->children.empty() || data->children.front().id!="image-analysis-data-points-custom") return std::nullopt;
    const auto dynamic=data->children.size()-1;
    if (dynamic>measurement_data_point_dynamic_capacity) return std::nullopt;
    return measurement_data_point_dynamic_capacity-dynamic;
}

// Project detached settings to the caller-owned menu. Custom opens a detailed
// editor and stays disabled; saved presets invoke the supplied owner callback.
// Callbacks carry copied identities and the owner must recheck its generation.
inline bool project_measurement_data_point_menu(std::vector<ii::gui::AppMenuItem>& menus,
        const MeasurementDataPointSession& session, bool ready, std::size_t page,
        std::function<void(std::string)> select, std::function<void(std::size_t)> navigate) {
    using ii::gui::AppMenuItem;
    const auto image=std::ranges::find(menus,"image",&AppMenuItem::id);
    if (image==menus.end()) return false;
    const auto analysis=std::ranges::find(image->children,"image-analysis",&AppMenuItem::id);
    if (analysis==image->children.end()) return false;
    const auto data=std::ranges::find(analysis->children,"image-analysis-data-points",&AppMenuItem::id);
    if (data==analysis->children.end() || data->children.empty() ||
        data->children.front().id!="image-analysis-data-points-custom") return false;
    const auto& entries=session.entries;
    const auto pages=entries.empty() ? 1 : 1+(entries.size()-1)/measurement_data_point_page_size;
    page=std::min(page,pages-1);
    std::vector<AppMenuItem> rows{data->children.front()};
    const auto first=page*measurement_data_point_page_size;
    const auto end=first+std::min(measurement_data_point_page_size,entries.size()-first);
    for (auto index=first;index<end;++index) {
        const auto& preset=entries[index];
        AppMenuItem row{.id="image-analysis-data-point-preset-"+std::to_string(index),.title=preset.name,
                        .enabled=ready && session.loaded && bool(select),
                        .checked=session.selected_preset && *session.selected_preset==preset.id};
        row.triggered=[select,id=preset.id] {if (select) select(id);};
        rows.push_back(std::move(row));
    }
    if (pages>1) {
        AppMenuItem previous{.id="image-analysis-data-point-previous",.title="Previous Data Point Presets",
                             .enabled=page>0 && bool(navigate)};
        previous.triggered=[navigate,page] {if (navigate && page) navigate(page-1);};
        rows.push_back(std::move(previous));
        AppMenuItem next{.id="image-analysis-data-point-next",.title="Next Data Point Presets",
                         .enabled=page+1<pages && bool(navigate)};
        next.triggered=[navigate,page,pages] {if (navigate && page+1<pages) navigate(page+1);};
        rows.push_back(std::move(next));
    }
    data->children.swap(rows); return true;
}
} // namespace congregation::native

#pragma once
#include "MeasurementScaleCatalog.h"
#include "MeasurementScaleMenuCapacity.h"
#include <iiGUI>
#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// Count only this menu's future dynamic rows. The caller combines independent
// reservations before publishing any menu, and retains ownership of the tree.
[[nodiscard]] inline std::optional<std::size_t>
measurement_scale_reserved_capacity(const std::vector<ii::gui::AppMenuItem>& menus) {
    using ii::gui::AppMenuItem;
    const auto image=std::ranges::find(menus,"image",&AppMenuItem::id);
    if (image==menus.end()) return std::size_t{0};
    const auto analysis=std::ranges::find(image->children,"image-analysis",&AppMenuItem::id);
    if (analysis==image->children.end()) return std::size_t{0};
    const auto scale=std::ranges::find(analysis->children,"image-measurement-scale",&AppMenuItem::id);
    if (scale==analysis->children.end()) return std::size_t{0};
    if (scale->children.size()<2) return std::nullopt;
    const auto dynamic=scale->children.size()-2;
    if (dynamic>measurement_scale_dynamic_capacity) return std::nullopt;
    return measurement_scale_dynamic_capacity-dynamic;
}

// Replace owned dynamic rows while retaining the default action and deferred
// custom dialog. The owner rechecks document identity and catalog generation.
inline bool project_measurement_scale_menu(std::vector<ii::gui::AppMenuItem>& menus,
        const MeasurementScaleSession& session,const std::optional<iiSharedCanvas::DocumentMeasurementScale>& current,
        bool ready,std::size_t page,std::function<void(std::string)> apply,
        std::function<void(std::size_t)> navigate) {
    using ii::gui::AppMenuItem;
    const auto image=std::ranges::find(menus,"image",&AppMenuItem::id);
    if (image==menus.end()) return false;
    const auto analysis=std::ranges::find(image->children,"image-analysis",&AppMenuItem::id);
    if (analysis==image->children.end()) return false;
    const auto scale=std::ranges::find(analysis->children,"image-measurement-scale",&AppMenuItem::id);
    if (scale==analysis->children.end() || scale->children.size()<2 ||
        scale->children[0].id!="image-measurement-default" || scale->children[1].id!="image-measurement-custom") return false;
    const auto& entries=session.entries;
    const auto pages=entries.empty() ? 1 : 1+(entries.size()-1)/measurement_scale_page_size;
    page=std::min(page,pages-1);
    std::vector<AppMenuItem> rows(scale->children.begin(),scale->children.begin()+2);
    rows[0].enabled=ready;rows[0].checked=!current;
    const auto first=page*measurement_scale_page_size;
    const auto end=first+std::min(measurement_scale_page_size,entries.size()-first);
    for (auto index=first;index<end;++index) {
        const auto& preset=entries[index];
        AppMenuItem row{.id="image-measurement-preset-"+std::to_string(index),.title=preset.name,
                        .enabled=ready && session.loaded && bool(apply),.checked=current && *current==preset.scale};
        row.triggered=[apply,id=preset.id] {if (apply) apply(id);};rows.push_back(std::move(row));
    }
    if (pages>1) {
        AppMenuItem previous{.id="image-measurement-previous",.title="Previous Measurement Scales",
                             .enabled=page>0 && bool(navigate)};
        previous.triggered=[navigate,page] {if (navigate && page) navigate(page-1);};rows.push_back(std::move(previous));
        AppMenuItem next{.id="image-measurement-next",.title="Next Measurement Scales",
                         .enabled=page+1<pages && bool(navigate)};
        next.triggered=[navigate,page,pages] {if (navigate && page+1<pages) navigate(page+1);};rows.push_back(std::move(next));
    }
    scale->children.swap(rows);return true;
}
} // namespace congregation::native

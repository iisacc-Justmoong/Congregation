#include <Application/MeasurementScaleMenu.h>

#include <stdexcept>
#include <vector>

using namespace congregation::native;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

// The document and measurement menus reserve their own independent pages.
// This pure projection never creates a window or accesses persistent state.
int main() {
    using ii::gui::AppMenuItem;
    std::vector<AppMenuItem> menus{{.id="image",.children={{.id="image-analysis",.children={{
        .id="image-measurement-scale",.children={{.id="image-measurement-default"},
                                                   {.id="image-measurement-custom"}}}}}}}};
    auto& rows=menus.front().children.front().children.front().children;
    require(measurement_scale_reserved_capacity(menus)==measurement_scale_dynamic_capacity,
            "An empty measurement list did not reserve its complete page");
    rows.push_back({.id="preset"});
    require(measurement_scale_reserved_capacity(menus)==measurement_scale_dynamic_capacity-1,
            "A projected measurement row was not counted");
    while (rows.size()<measurement_scale_dynamic_capacity+3) rows.push_back({.id="extra"});
    require(!measurement_scale_reserved_capacity(menus),"An oversized measurement page was accepted");
    require(measurement_scale_reserved_capacity({})==0,"An absent menu reserved unrelated capacity");
    return 0;
}

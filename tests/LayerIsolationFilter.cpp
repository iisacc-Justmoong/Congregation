#include <Timeline/LayerIsolationFilter.h>

#include <stdexcept>
#include <vector>

using congregation::native::LayerFilterRow;
using congregation::native::visible_layer_rows;

// A filter is a projection of caller-owned rows, not a document visibility edit.
int main() {
    const std::vector<LayerFilterRow> rows{{"paint", false}, {"audio", true}, {"background", false}};
    const std::vector<std::string> selected{"paint", "background"};
    if (visible_layer_rows(rows, true, std::span<const std::string>(selected)) != std::vector<std::size_t>{0, 2})
        throw std::runtime_error("Isolation must show every selected layer and exclude audio");
    if (visible_layer_rows(rows, false, "paint") != std::vector<std::size_t>{0, 1, 2})
        throw std::runtime_error("Disabled isolation changed the row order");
    if (visible_layer_rows(rows, true, "background") != std::vector<std::size_t>{2})
        throw std::runtime_error("Isolation did not retain only the selected artwork row");
    if (!visible_layer_rows(rows, true, "audio").empty() || !visible_layer_rows(rows, true, "").empty())
        throw std::runtime_error("Isolation displayed an audio track or missing selection");
    if (visible_layer_rows(rows, true, "paint") != std::vector<std::size_t>{0} ||
        visible_layer_rows(rows, false, "") != std::vector<std::size_t>{0, 1, 2})
        throw std::runtime_error("Selection changes or restoring the filter changed source rows");
}

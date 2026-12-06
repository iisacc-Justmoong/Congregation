#include <Timeline/LayerNameFilter.h>

#include <stdexcept>
#include <vector>

using congregation::native::LayerNameRow;
using congregation::native::matching_layer_rows;

// Input rows are caller-owned: search must neither change selection nor data.
int main() {
    const std::vector<LayerNameRow> rows{
        {"one", "Ink Layer", false}, {"audio", "Ink audio", true},
        {"two", "잉크 레이어", false}, {"three", "CAFÉ", false}};
    const auto all = matching_layer_rows(rows, "");
    if (!all || *all != std::vector<std::size_t>{0, 2, 3})
        throw std::runtime_error("Empty layer query did not preserve layer order");
    const auto english = matching_layer_rows(rows, "ink");
    if (!english || *english != std::vector<std::size_t>{0})
        throw std::runtime_error("Layer name search is not case-insensitive or included audio");
    const auto korean = matching_layer_rows(rows, "레이어");
    if (!korean || *korean != std::vector<std::size_t>{2})
        throw std::runtime_error("Layer name search lost Unicode input");
    const auto accent = matching_layer_rows(rows, "café");
    if (!accent || *accent != std::vector<std::size_t>{3})
        throw std::runtime_error("Case folding failed for an accented layer name");
    const auto without_accent = matching_layer_rows(rows, "cafe");
    if (!without_accent || !without_accent->empty())
        throw std::runtime_error("Layer name search unexpectedly ignored accents");
    const auto none = matching_layer_rows(rows, "no match");
    if (!none || !none->empty())
        throw std::runtime_error("Layer name search returned an unrelated row");
    const auto malformed = matching_layer_rows(rows, std::string("\xff", 1));
    if (malformed)
        throw std::runtime_error("Invalid UTF-8 was accepted");
}

#include <Application/PixelRatioCatalog.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const PixelRatioEntry* find(const std::vector<PixelRatioEntry>& entries, const std::string& id) {
    const auto item = std::ranges::find(entries, id, &PixelRatioEntry::id);
    return item == entries.end() ? nullptr : &*item;
}
}

int main() try {
    const auto real_defaults = default_pixel_ratio_catalog();
    check(real_defaults.size() == 8 && find(real_defaults, "view-aspect-pal") &&
          find(real_defaults, "view-aspect-pal")->numerator == 768 &&
          find(real_defaults, "view-aspect-pal")->denominator == 702,
          "the application and independent catalog lost their shared broadcast defaults");
    const std::vector<PixelRatioEntry> defaults{
        {"square", "Square", 1, 1, true}, {"broadcast", "Broadcast", 10, 11, true}};
    auto current = defaults;
    PixelRatioRequest request{PixelRatioOperation::define, "custom-1", "작업용", "1.25"};
    auto result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && result->size() == 3 && find(*result, "custom-1") &&
          *find(*result, "custom-1") == PixelRatioEntry{"custom-1", "작업용", 5, 4, false} &&
          current == defaults, "definition must return a detached exact rational");
    current = *result;
    const auto saved = current;
    request.id = "custom-2"; request.name = "half"; request.factor = "5e-1";
    result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && find(*result, "custom-2") && find(*result, "custom-2")->numerator == 1 &&
          find(*result, "custom-2")->denominator == 2, "scientific notation did not stay exact");
    request.id = "precision"; request.name = "Precision";
    request.factor = "0.0000000004656612873077392578125";
    const auto precise = execute_pixel_ratio_catalog(current, defaults, request);
    check(precise && find(*precise, "precision") && find(*precise, "precision")->numerator == 1 &&
          find(*precise, "precision")->denominator == 2147483648U,
          "a long decimal that fits in 32-bit components was rounded or rejected");
    request.id = "maximum"; request.name = "Maximum"; request.factor = "4294967295";
    const auto maximum = execute_pixel_ratio_catalog(current, defaults, request);
    check(maximum && find(*maximum, "maximum") && find(*maximum, "maximum")->numerator == 4294967295U,
          "the maximum representable numerator was rejected");
    current = *result;
    const auto two_custom = current;
    for (const auto& factor : {"0", "-1", "nan", "inf", "1.2x", "1e1000", "0.0000000001", "4294967296", ""}) {
        request.id = "invalid"; request.name = "invalid"; request.factor = factor;
        check(!execute_pixel_ratio_catalog(current, defaults, request) && current == two_custom,
              "invalid or unrepresentable factor changed the catalog");
    }
    request.factor = "2"; request.id = "custom-1"; request.name = "Other";
    check(!execute_pixel_ratio_catalog(current, defaults, request), "duplicate ID was accepted");
    request.id = "other"; request.name = "작업용";
    check(!execute_pixel_ratio_catalog(current, defaults, request), "duplicate name was accepted");
    request.name = "bad\nname";
    check(!execute_pixel_ratio_catalog(current, defaults, request), "control character was accepted");
    request.name = "   ";
    check(!execute_pixel_ratio_catalog(current, defaults, request), "blank name was accepted");
    request.name = std::string("\xC0\x80", 2);
    check(!execute_pixel_ratio_catalog(current, defaults, request), "invalid UTF-8 was accepted");
    request.name = "Square";
    check(!execute_pixel_ratio_catalog(current, defaults, request), "a built-in name was reused");

    request = {PixelRatioOperation::erase, "broadcast"};
    result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && result->size() == 3 && !find(*result, "broadcast") && current == two_custom,
          "deleting a default did not preserve the original and custom entries");
    current = *result;
    request = {PixelRatioOperation::reset_append};
    result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && result->size() == 4 && (*result)[0] == defaults[0] && (*result)[1] == defaults[1] &&
          find(*result, "custom-1") && find(*result, "custom-2"),
          "append did not restore defaults and preserve custom entries");
    current = *result;
    result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && *result == current, "append reset duplicated defaults");
    request = {PixelRatioOperation::reset_replace};
    result = execute_pixel_ratio_catalog(current, defaults, request);
    check(result && *result == defaults && current.size() == 4, "replace reset did not retain only defaults");
    request = {PixelRatioOperation::erase, "missing"};
    check(!execute_pixel_ratio_catalog(current, defaults, request), "unknown preset deletion succeeded");
    auto corrupt = saved; corrupt.push_back(corrupt.back());
    request = {PixelRatioOperation::reset_append};
    check(!execute_pixel_ratio_catalog(corrupt, defaults, request), "a corrupt input catalog was silently replaced");
    corrupt = saved; corrupt[0].numerator = 9;
    check(!execute_pixel_ratio_catalog(corrupt, defaults, request), "a changed built-in preset was silently trusted");
    std::cout << "PIXEL_RATIO_CATALOG_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

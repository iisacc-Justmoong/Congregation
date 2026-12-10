#include "PrintCupsSubmit.h"
#include <algorithm>
#include <new>
#include <set>
#include <vector>

namespace congregation::native {
namespace {
// Validate borrowed strings before any device access. Embedded NUL cannot be
// passed safely to the CUPS C API; the caller retains ownership of the text.
bool valid_text(std::string_view value, std::size_t maximum, bool required) noexcept {
    return (!required || !value.empty()) && value.size() <= maximum && value.find('\0') == std::string_view::npos;
}
// CUPS also accepts legacy PPD option names such as PageSize and InputSlot.
// Restrict them to the printable ASCII keyword characters those files allow.
bool valid_name(std::string_view value) noexcept {
    if (!valid_text(value, 128, true)) return false;
    for (const unsigned char c : value)
        if (c < 33 || c > 126 || c == ',' || c == '/' || c == ':') return false;
    return true;
}
}
std::expected<std::vector<CupsOption>, std::string_view>
prepare_cups_submission(const CupsSubmitRequest& request) noexcept {
    if (!request.connection || !request.destination || !request.information ||
        !valid_text(request.title, 255, true) || request.pdf.size() < 5 || request.pdf.size() > request.maximum_bytes ||
        request.options.size() > 256 || !std::equal(request.pdf.begin(), request.pdf.begin() + 5, "%PDF-"))
        return std::unexpected("Invalid CUPS print request");
    try {
        std::set<std::string> names;
        std::vector<CupsOption> options;
        options.reserve(request.options.size() + 1);
        for (const auto& option : request.options) {
            if (!valid_name(option.name) || !valid_text(option.value, 4096, true))
                return std::unexpected("Invalid or duplicate printer option");
            auto key = option.name;
            for (auto& c : key) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
            if (!names.insert(key).second) return std::unexpected("Invalid or duplicate printer option");
            if (key != "copies") options.push_back(option);
        }
        options.push_back({"copies", "1"});
        return options;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare printer options");
    }
}
} // namespace congregation::native

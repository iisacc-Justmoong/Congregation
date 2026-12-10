#include "PixelRatioCatalog.h"
#include "PixelRatioBuiltins.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace congregation::native {
namespace {
using Catalog = std::vector<PixelRatioEntry>;

// Reject malformed UTF-8 and invisible ASCII controls before a value can be
// persisted or projected to a platform menu. The bound also limits work for
// untrusted independent-agent input; the caller retains the original text.
bool valid_text(std::string_view text)
{
    if (text.empty() || text.size() > 1024) return false;
    bool content = false;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        if (lead < 0x80) {
            if (lead < 0x20 || lead == 0x7f) return false;
            content |= lead != ' ';
            ++i;
            continue;
        }
        std::size_t length = 0;
        if (lead >= 0xc2 && lead <= 0xdf) length = 2;
        else if (lead >= 0xe0 && lead <= 0xef) length = 3;
        else if (lead >= 0xf0 && lead <= 0xf4) length = 4;
        else return false;
        if (text.size() - i < length) return false;
        const auto second = static_cast<unsigned char>(text[i + 1]);
        if ((second & 0xc0) != 0x80 || (lead == 0xe0 && second < 0xa0) ||
            (lead == 0xed && second >= 0xa0) || (lead == 0xf0 && second < 0x90) ||
            (lead == 0xf4 && second >= 0x90)) return false;
        for (std::size_t j = 2; j < length; ++j)
            if ((static_cast<unsigned char>(text[i + j]) & 0xc0) != 0x80) return false;
        content = true;
        i += length;
    }
    return content;
}

// Decimal long division avoids platform-dependent floating point rounding and
// non-portable integer extensions. A positive decimal factor is stored as an
// exact reduced 32-bit rational or rejected before the catalog is changed.
void divide_decimal(std::string& digits, unsigned divisor)
{
    unsigned carry = 0;
    for (char& digit : digits) {
        const auto value = carry * 10 + unsigned(digit - '0');
        digit = static_cast<char>('0' + value / divisor);
        carry = value % divisor;
    }
    const auto first = digits.find_first_not_of('0');
    if (first == std::string::npos) digits = "0";
    else if (first) digits.erase(0, first);
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> parse_factor(std::string_view input)
{
    if (input.empty() || input.size() > 1024) return std::nullopt;
    std::size_t position = 0;
    if (input[position] == '+') ++position;
    if (position == input.size() || input[position] == '-') return std::nullopt;
    std::string digits;
    digits.reserve(input.size());
    bool decimal = false, any = false;
    int fractional = 0;
    while (position < input.size()) {
        const char ch = input[position];
        if (ch >= '0' && ch <= '9') {
            digits.push_back(ch);
            if (decimal) ++fractional;
            any = true;
        } else if (ch == '.' && !decimal) {
            decimal = true;
        } else break;
        ++position;
    }
    if (!any) return std::nullopt;
    int exponent = 0;
    if (position < input.size() && (input[position] == 'e' || input[position] == 'E')) {
        ++position;
        bool negative = false;
        if (position < input.size() && (input[position] == '+' || input[position] == '-'))
            negative = input[position++] == '-';
        const auto start = position;
        while (position < input.size() && input[position] >= '0' && input[position] <= '9') {
            const auto digit = input[position++] - '0';
            if (exponent > (4096 - digit) / 10) return std::nullopt;
            exponent = exponent * 10 + digit;
        }
        if (position == start) return std::nullopt;
        if (negative) exponent = -exponent;
    }
    if (position != input.size()) return std::nullopt;
    const auto first = digits.find_first_not_of('0');
    if (first == std::string::npos) return std::nullopt;
    if (first) digits.erase(0, first);
    int scale = fractional - exponent;
    while (digits.size() > 1 && digits.back() == '0') { digits.pop_back(); --scale; }

    int twos = std::max(0, scale), fives = twos;
    while (twos && (digits.back() - '0') % 2 == 0) { divide_decimal(digits, 2); --twos; }
    while (fives && (digits.back() == '0' || digits.back() == '5')) { divide_decimal(digits, 5); --fives; }
    constexpr auto limit = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t numerator = 0, denominator = 1;
    for (const char ch : digits) {
        const auto digit = static_cast<unsigned>(ch - '0');
        if (numerator > (limit - digit) / 10) return std::nullopt;
        numerator = numerator * 10 + digit;
    }
    for (int power = 0; power < -scale; ++power) {
        if (numerator > limit / 10) return std::nullopt;
        numerator *= 10;
    }
    for (int power = 0; power < twos; ++power) {
        if (denominator > limit / 2) return std::nullopt;
        denominator *= 2;
    }
    for (int power = 0; power < fives; ++power) {
        if (denominator > limit / 5) return std::nullopt;
        denominator *= 5;
    }
    return std::pair{numerator, denominator};
}

// Defaults are externally supplied immutable definitions. Even a temporarily
// deleted default keeps its identity and name reserved for future reset.
bool valid_catalog(const Catalog& current, const Catalog& defaults)
{
    std::set<std::string> default_ids, default_names, ids, names;
    for (const auto& entry : defaults)
        if (!entry.builtin || !valid_text(entry.id) || !valid_text(entry.name) ||
            !entry.numerator || !entry.denominator || !default_ids.insert(entry.id).second ||
            !default_names.insert(entry.name).second) return false;
    for (const auto& entry : current) {
        if (!valid_text(entry.id) || !valid_text(entry.name) || !entry.numerator || !entry.denominator ||
            !ids.insert(entry.id).second || !names.insert(entry.name).second) return false;
        if (entry.builtin) {
            const auto match = std::ranges::find(defaults, entry.id, &PixelRatioEntry::id);
            if (match == defaults.end() || *match != entry) return false;
        } else if (default_ids.contains(entry.id) || default_names.contains(entry.name)) return false;
    }
    return true;
}
} // namespace

std::vector<PixelRatioEntry> default_pixel_ratio_catalog()
{
    std::vector<PixelRatioEntry> result;
    for (const auto& value : builtin_pixel_ratios())
        result.push_back({std::string(value.id), std::string(value.title), value.numerator, value.denominator, true});
    return result;
}

std::expected<std::vector<PixelRatioEntry>, std::string>
execute_pixel_ratio_catalog(const std::vector<PixelRatioEntry>& current,
                            const std::vector<PixelRatioEntry>& defaults,
                            const PixelRatioRequest& request)
{
    if (!valid_catalog(current, defaults)) return std::unexpected("The pixel ratio catalog is invalid");
    if (request.operation == PixelRatioOperation::define) {
        const auto ratio = parse_factor(request.factor);
        if (!valid_text(request.id) || !valid_text(request.name) || !ratio)
            return std::unexpected("A valid identity, name and positive representable factor are required");
        const auto used = [&](const PixelRatioEntry& entry) {
            return entry.id == request.id || entry.name == request.name;
        };
        if (std::ranges::any_of(current, used) || std::ranges::any_of(defaults, used))
            return std::unexpected("The pixel ratio identity or name already exists");
        auto next = current;
        next.push_back({request.id, request.name, ratio->first, ratio->second, false});
        return next;
    }
    if (request.operation == PixelRatioOperation::erase) {
        auto next = current;
        const auto found = std::ranges::find(next, request.id, &PixelRatioEntry::id);
        if (found == next.end()) return std::unexpected("The pixel ratio preset does not exist");
        next.erase(found);
        return next;
    }
    if (request.operation == PixelRatioOperation::reset_replace) return defaults;
    if (request.operation == PixelRatioOperation::reset_append) {
        auto next = defaults;
        for (const auto& entry : current) if (!entry.builtin) next.push_back(entry);
        return next;
    }
    return std::unexpected("Unsupported pixel ratio operation");
}
} // namespace congregation::native

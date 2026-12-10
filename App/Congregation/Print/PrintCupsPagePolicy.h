#pragma once
#include "PrintCupsDefaults.h"
#include "PrintCupsPrinter.h"
#include <iiPrint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace congregation::native {
// All information is a detached, caller-owned snapshot. User options override
// destination defaults; duplex media must describe the same selected paper.
// Fallback orientation and sides are chosen explicitly when neither source
// names them; the function never queries system defaults.
struct CupsPagePolicyRequest final {
    const CupsMediaSnapshot& media;
    const CupsMediaSnapshot* duplex_media;
    const CupsJobDefaults& defaults;
    std::span<const CupsOption> user_options;
    int fallback_orientation;
    std::string_view fallback_sides;
};
// Physical sizes and margins are in oriented sheet millimeters. Submission
// options are a separate copy; the original saved settings remain unchanged.
struct CupsPagePolicy final {
    ii::print::Size paper;
    ii::print::Margins margins;
    ii::print::Orientation orientation;
    std::vector<CupsOption> options;
};
// Resolve supported settings without accessing a device. Conflicting options,
// unsupported page transformations or unverified duplex margins fail before
// submission and return no partial policy. Independent inputs are thread-safe.
[[nodiscard]] std::expected<CupsPagePolicy,std::string_view>
plan_cups_page_policy(const CupsPagePolicyRequest&);
} // namespace congregation::native

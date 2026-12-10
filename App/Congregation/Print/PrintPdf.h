#pragma once
#include "PrintFrame.h"
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// The caller retains the prepared frame and supplies both a verified sRGB ICC
// profile and an output budget. The profile is embedded rather than leaving
// RGB interpretation to an unspecified printer default.
struct PrintPdfRequest final {
    const PreparedPrintFrame& frame;
    std::span<const std::uint8_t> srgb_profile;
    std::uint64_t maximum_bytes;
};

// Encode ICC-tagged RGB, physical sheet size and the layout's clipping and
// placement. Invalid or inconsistent inputs and resource failures return an
// error without a partial document; no printer or external state is accessed.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
encode_print_pdf(const PrintPdfRequest&);

// Stateless API wrapper. Callers own all input and output and must serialize
// changes to the borrowed frame for the duration of this call.
class PrintPdfEncoding final {
  public:
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
    execute(const PrintPdfRequest&) const;
};
} // namespace congregation::native

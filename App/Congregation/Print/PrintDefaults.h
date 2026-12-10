#pragma once
#include <iiPrint>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// Owner-supplied first-use values. An existing app-specific print setting, if
// available, takes precedence. No system configuration or file is accessed.
struct PrintDefaults final {
    ii::print::Scaling scaling;
    double percent;
    std::uint32_t opaque_matte_argb;
    std::uint64_t maximum_pixels;
    std::size_t maximum_raster_bytes;
    std::size_t maximum_pdf_bytes;
    std::uint64_t maximum_snapshot_bytes;
    int timeout_ms;
    int fallback_orientation;
    std::string fallback_sides;
    std::string profile_name;
    std::string profile_sha256;
};
// Parse one explicitly supplied resource. Missing, unknown, unsafe or
// out-of-range data fails before printer access and changes no external state.
[[nodiscard]] std::expected<PrintDefaults,std::string_view>
parse_print_defaults(std::string_view);
} // namespace congregation::native

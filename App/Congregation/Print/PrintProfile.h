#pragma once
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace congregation::native {
// The owner supplies an independently trusted SHA-256 identifying its chosen
// sRGB profile, plus a byte budget. The profile span remains borrowed only
// during this call; no files or global color settings are accessed.
struct PrintProfileRequest final {
    std::span<const std::uint8_t> bytes;
    std::string_view id;
    std::string_view trusted_srgb_sha256;
    std::size_t maximum_bytes;
};
// A verified detached copy; later changes to the input cannot change the
// profile that is embedded in a submitted PDF.
class VerifiedPrintProfile final {
  public:
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::string_view sha256() const noexcept { return sha256_; }
    [[nodiscard]] double version() const noexcept { return version_; }
  private:
    friend std::expected<VerifiedPrintProfile,std::string_view> verify_print_profile(const PrintProfileRequest&);
    VerifiedPrintProfile(std::vector<std::uint8_t> bytes,std::string sha256,double version)
        : bytes_(std::move(bytes)),sha256_(std::move(sha256)),version_(version) {}
    std::vector<std::uint8_t> bytes_;
    std::string sha256_;
    double version_;
};
// Authenticate the bytes against the caller's trusted sRGB identity and parse
// them with iiColorManager. Invalid, untrusted or unsupported ICC profiles
// fail before any printer call. The owner coordinates input access.
[[nodiscard]] std::expected<VerifiedPrintProfile,std::string_view>
verify_print_profile(const PrintProfileRequest&);
} // namespace congregation::native

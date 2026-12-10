#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
struct CupsOption final { std::string name; std::string value; };

// All handles are borrowed for this call. The caller owns the connection,
// destination, capability snapshot, PDF bytes and settings, and serializes
// access to the underlying connection. No system printer is looked up here.
struct CupsSubmitRequest final {
    void* connection;
    void* destination;
    void* information;
    std::string title;
    std::span<const std::uint8_t> pdf;
    std::span<const CupsOption> options;
    std::size_t maximum_bytes;
    // Optional, caller-owned cancellation data. It remains alive until return;
    // reading it never invokes a callback or changes the caller's state.
    const std::atomic_bool* stop_requested = nullptr;
};

// Pure preflight owns the returned options, preserves caller data and never
// accesses a printer. Option names are compared case-insensitively and copies
// is replaced with exactly one before the owner authorizes device submission.
[[nodiscard]] std::expected<std::vector<CupsOption>, std::string_view>
prepare_cups_submission(const CupsSubmitRequest&) noexcept;
} // namespace congregation::native

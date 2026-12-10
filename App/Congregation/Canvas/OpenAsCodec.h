#pragma once

#include <iiSharedCanvas>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace congregation::native {
// Detached result of a requested format. The caller owns the document and
// source; this value does not retain a file handle or mutate a workspace.
struct DecodedOpenAs {
    iiSharedCanvas::Document document;
    bool native_source = false;
};

// Decode exactly the explicitly named format, independent of the filename.
// Unsupported or mismatched input returns an error before any document owner
// is changed. The caller owns and serializes the path and filesystem access.
[[nodiscard]] std::expected<DecodedOpenAs, std::string>
decode_open_as(const std::filesystem::path&, std::string_view format);
} // namespace congregation::native

#pragma once
#include "PrintDefaults.h"
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace congregation::native {
// A detached, bounded resource snapshot; it contains no file handle or
// authority to reopen or modify the source directory after return.
struct PrintResources final {
    PrintDefaults defaults;
    std::vector<std::uint8_t> profile_bytes;
};
// Read only the owner-supplied absolute resource directory. Invalid settings,
// missing files and oversized input fail without consulting a printer. The
// caller owns scheduling and is responsible for authenticating the profile.
[[nodiscard]] std::expected<PrintResources,std::string>
load_print_resources(const std::filesystem::path& directory);
} // namespace congregation::native

#pragma once

#include "LayerQuickExport.h"
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {

// Publication owns only the paths it successfully created. An error can
// report earlier completed paths when a later write fails; existing files are
// never replaced and no automatic deletion of visible files is attempted.
struct QuickExportPublication {
    std::vector<std::filesystem::path> written;
    std::string error;
    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

// Publish fully encoded caller-owned assets inside the explicit directory.
// Filenames are portable, deterministic and case-insensitively unique within
// the request. Every destination is checked before the first write and each
// creation uses FileProvider's exclusive atomic publication. A concurrent
// conflict or I/O error returns the paths already published. The caller grants
// access to the directory and serializes any higher-level document state.
[[nodiscard]] QuickExportPublication publish_quick_export(
    const std::filesystem::path&, std::span<const QuickExportImage>);

} // namespace congregation::native

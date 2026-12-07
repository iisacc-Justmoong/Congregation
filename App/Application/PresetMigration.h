#pragma once

#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>

namespace congregation::native {

// Both absolute directories are granted by the caller. The source stays
// unchanged; the destination is the current application's catalog directory.
// No path is derived from a preset name and no directory is retained.
struct PresetMigrationRequest final {
    std::filesystem::path source_directory;
    std::filesystem::path destination_directory;
};

// Counts apply to one catalog kind. A collision is an existing identity or
// name; it is preserved in the destination and reported as skipped. Imported
// counts are nonzero only after that catalog's checked write has succeeded.
struct PresetMigrationCatalogResult final {
    std::string kind;
    std::size_t source_entries = 0;
    std::size_t imported_entries = 0;
    std::size_t skipped_entries = 0;
    bool written = false;
};

// A failure during publication is returned here rather than discarding the
// counts for earlier successful catalog writes. The remaining catalogs are
// untouched. Preflight failures return an error before any destination write.
struct PresetMigrationResult final {
    std::array<PresetMigrationCatalogResult, 3> catalogs;
    std::string publication_error;
};

// Preflight all supported source and destination catalogs, their merged size
// and their encoding before writing. Publication is atomic and checked per
// file, but not across the three files: a later failure is reported with the
// earlier committed counts. The caller serializes its own use of each catalog,
// supplies filesystem authority, and refreshes any retained catalog snapshots.
// Source files and existing colliding entries are never changed. No window,
// process-global state or open handle is retained. Synchronous execution may
// perform bounded disk I/O and should be placed off a window's event thread.
[[nodiscard]] std::expected<PresetMigrationResult, std::string>
execute_preset_migration(const PresetMigrationRequest& request);

} // namespace congregation::native

#include "PresetMigration.h"

#include "BrushPresetStore.h"
#include "CustomShapePresetStore.h"
#include "PatternPresetStore.h"
#include <iiFileProvider>

#include <algorithm>
#include <array>
#include <exception>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {

// The detached proposal owns the exact observed bytes and complete output. It
// cannot name an arbitrary child: every filename is chosen by this module.
struct Publication final {
    std::filesystem::path destination;
    std::optional<std::string> original;
    std::string bytes;
    std::size_t added = 0;
};

// A same-name or same-ID entry is never overwritten. Names use the exact
// comparison used by iiPresetManager. The input was already decoded and
// validated by its catalog owner; final aggregate limits are checked below.
template<class Entry, class Name>
std::size_t append_nonconflicting(std::vector<Entry>& destination,
                                  const std::vector<Entry>& source, Name name,
                                  std::size_t& skipped) {
    std::size_t added = 0;
    for (const auto& entry : source) {
        const auto found = std::find_if(destination.begin(), destination.end(), [&](const Entry& existing) {
            return existing.id == entry.id || name(existing) == name(entry);
        });
        if (found != destination.end()) { ++skipped; continue; }
        destination.push_back(entry);
        ++added;
    }
    return added;
}

} // namespace

std::expected<PresetMigrationResult, std::string>
execute_preset_migration(const PresetMigrationRequest& request) {
    try {
        const auto invalid_path = [](const std::filesystem::path& path) {
            return !path.is_absolute() ||
                path.native().find(std::filesystem::path::value_type{}) != std::filesystem::path::string_type::npos;
        };
        if (invalid_path(request.source_directory) || invalid_path(request.destination_directory))
            return std::unexpected("Absolute preset directories without embedded NUL characters are required");
        std::error_code error;
        const auto source = std::filesystem::canonical(request.source_directory, error);
        if (error || !std::filesystem::is_directory(source, error) || error)
            return std::unexpected("The previous preset directory is unavailable");
        const auto destination = std::filesystem::weakly_canonical(request.destination_directory, error);
        if (error || source == destination)
            return std::unexpected("The previous and current preset directories must be distinct");

        const auto source_brush = execute_brush_preset_store({.store=source / "brush-presets.json"});
        const auto source_pattern = execute_pattern_preset_store({.store=source / "pattern-presets.json"});
        const auto source_shape = execute_custom_shape_preset_store({.store=source / "shape-presets.json"});
        if (!source_brush) return std::unexpected("Previous brush presets: " + source_brush.error());
        if (!source_pattern) return std::unexpected("Previous pattern presets: " + source_pattern.error());
        if (!source_shape) return std::unexpected("Previous shape presets: " + source_shape.error());
        if (!source_brush->original && !source_pattern->original && !source_shape->original)
            return std::unexpected("No Congregation preset catalogs were found in the selected directory");

        auto current_brush = execute_brush_preset_store({.store=destination / "brush-presets.json"});
        auto current_pattern = execute_pattern_preset_store({.store=destination / "pattern-presets.json"});
        auto current_shape = execute_custom_shape_preset_store({.store=destination / "shape-presets.json"});
        if (!current_brush) return std::unexpected("Current brush presets: " + current_brush.error());
        if (!current_pattern) return std::unexpected("Current pattern presets: " + current_pattern.error());
        if (!current_shape) return std::unexpected("Current shape presets: " + current_shape.error());

        PresetMigrationResult result{{PresetMigrationCatalogResult{.kind="brush"},
                                      PresetMigrationCatalogResult{.kind="pattern"},
                                      PresetMigrationCatalogResult{.kind="shape"}}, {}};
        result.catalogs[0].source_entries = source_brush->entries.size();
        result.catalogs[1].source_entries = source_pattern->entries.size();
        result.catalogs[2].source_entries = source_shape->entries.size();
        std::array<Publication, 3> publications;
        publications[0].destination = destination / "brush-presets.json";
        publications[1].destination = destination / "pattern-presets.json";
        publications[2].destination = destination / "shape-presets.json";
        publications[0].original = std::move(current_brush->original);
        publications[1].original = std::move(current_pattern->original);
        publications[2].original = std::move(current_shape->original);

        publications[0].added = append_nonconflicting(current_brush->entries, source_brush->entries,
            [](const StoredBrushPreset& value) -> const std::string& { return value.preset.name; },
            result.catalogs[0].skipped_entries);
        publications[1].added = append_nonconflicting(current_pattern->entries, source_pattern->entries,
            [](const StoredPatternPreset& value) -> const std::string& { return value.name; },
            result.catalogs[1].skipped_entries);
        publications[2].added = append_nonconflicting(current_shape->entries, source_shape->entries,
            [](const StoredCustomShapePreset& value) -> const std::string& { return value.name; },
            result.catalogs[2].skipped_entries);

        // Validate every changed catalog before the first irreversible file
        // publication, including aggregate geometry, pixel and byte limits.
        if (publications[0].added) {
            auto bytes = encode_brush_preset_catalog(current_brush->entries);
            if (!bytes) return std::unexpected("Brush migration: " + bytes.error());
            publications[0].bytes = std::move(*bytes);
        }
        if (publications[1].added) {
            auto bytes = encode_pattern_preset_catalog(current_pattern->entries);
            if (!bytes) return std::unexpected("Pattern migration: " + bytes.error());
            publications[1].bytes = std::move(*bytes);
        }
        if (publications[2].added) {
            auto bytes = encode_custom_shape_preset_catalog(current_shape->entries);
            if (!bytes) return std::unexpected("Shape migration: " + bytes.error());
            publications[2].bytes = std::move(*bytes);
        }

        if (std::ranges::any_of(publications, [](const Publication& value) { return value.added != 0; })) {
            try { iiFileProvider::native::File::createDirectories(destination); }
            catch (const std::exception& failure) {
                result.publication_error = std::string("Cannot prepare the current preset directory: ") + failure.what();
                return result;
            }
        }

        for (std::size_t index = 0; index < publications.size(); ++index) {
            const auto& publication = publications[index];
            if (!publication.added) continue;
            try {
                if (publication.original)
                    iiFileProvider::native::File::update(publication.destination, *publication.original, publication.bytes);
                else
                    iiFileProvider::native::File::create(publication.destination, publication.bytes);
                result.catalogs[index].written = true;
                result.catalogs[index].imported_entries = publication.added;
            } catch (const std::exception& failure) {
                result.publication_error = result.catalogs[index].kind + " presets: " + failure.what();
                break;
            }
        }
        return result;
    } catch (const std::exception& failure) {
        return std::unexpected(failure.what());
    }
}

} // namespace congregation::native

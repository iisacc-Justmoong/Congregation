#include "PatternPresetStore.h"

#include <iiFileProvider>
#include <iiJson>
#include <iiPresetManager>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

namespace congregation::native {
namespace {
using ii::json::Value;
using Catalog = std::vector<StoredPatternPreset>;
constexpr std::size_t maximum_bytes = pattern_catalog_maximum_bytes;
constexpr std::size_t maximum_entries = 128;
constexpr std::size_t maximum_pixels = pattern_catalog_maximum_pixels;

// iiPresetManager owns metadata validation and conflict rules; the application
// separately validates its color tile and bounded storage representation.
std::expected<void, std::string> validate(const Catalog& entries) {
    if (entries.size() > maximum_entries) return std::unexpected("The pattern catalog is full");
    std::vector<ii::preset::Preset> catalog;
    std::size_t total = 0;
    for (const auto& entry : entries) {
        const auto& tile = entry.tile;
        if (entry.id.size() > 1024 || entry.name.size() > 1024 ||
            entry.name.find_first_not_of(" \t\r\n") == std::string::npos ||
            tile.width <= 0 || tile.height <= 0 ||
            std::uint64_t(tile.width) * std::uint64_t(tile.height) != tile.pixels.size() ||
            tile.pixels.size() > maximum_pixels - total)
            return std::unexpected("The pattern preset is invalid or exceeds the catalog limit");
        total += tile.pixels.size();
        ii::preset::DefineRequest request{entry.id, ii::preset::Kind::pattern, entry.name,
                                          "Patterns", entry.id};
        auto proposal = ii::preset::define(catalog, request);
        if (proposal.error != ii::preset::Error::none) return std::unexpected(proposal.message);
        catalog = std::move(proposal.catalog);
    }
    return {};
}

// iiJson stores integral values as either signed or unsigned. Reject negative
// values before interpreting sizes, and leave all multiplication bounded.
std::optional<std::uint64_t> unsigned_number(const Value& value) {
    if (const auto* number = std::get_if<std::uint64_t>(&value.storage())) return *number;
    if (const auto* number = std::get_if<std::int64_t>(&value.storage()); number && *number >= 0)
        return static_cast<std::uint64_t>(*number);
    return std::nullopt;
}
int hexadecimal(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

// Eight explicit hexadecimal digits per ARGB pixel give a portable, lossless
// representation independent of byte order and optional image codec support.
std::expected<Catalog, std::string> decode(std::string_view bytes) {
    auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!parsed) return std::unexpected("The pattern catalog is not valid JSON");
    const auto object = parsed->get<Value::Object>();
    const auto version = parsed->find("version"), values = parsed->find("entries");
    if (!object || object->get().size() != 2 || !version || !values ||
        unsigned_number(version->get()) != std::uint64_t{1})
        return std::unexpected("The pattern catalog schema is unsupported");
    const auto list = values->get().get<Value::Array>();
    if (!list || list->get().size() > maximum_entries)
        return std::unexpected("The pattern catalog list is invalid");
    Catalog entries;
    entries.reserve(list->get().size());
    std::size_t total = 0;
    for (const auto& value : list->get()) {
        const auto record = value.get<Value::Object>();
        const auto id = value.find("id"), name = value.find("name"), width = value.find("width"),
                   height = value.find("height"), pixels = value.find("pixels");
        if (!record || record->get().size() != 5 || !id || !name || !width || !height || !pixels)
            return std::unexpected("A pattern catalog entry is incomplete");
        const auto id_text = id->get().get<std::string>(), name_text = name->get().get<std::string>(),
                   encoded = pixels->get().get<std::string>();
        const auto w = unsigned_number(width->get()), h = unsigned_number(height->get());
        if (!id_text || !name_text || !encoded || !w || !h || *w == 0 || *h == 0 ||
            *w > std::uint64_t(std::numeric_limits<int>::max()) ||
            *h > std::uint64_t(std::numeric_limits<int>::max()) || *w > maximum_pixels / *h)
            return std::unexpected("A pattern catalog entry has invalid dimensions");
        const auto count = std::size_t(*w * *h);
        if (count > maximum_pixels - total || encoded->get().size() != count * 8)
            return std::unexpected("A pattern tile exceeds the catalog limit");
        total += count;
        ::RasterLayer tile;
        tile.width = static_cast<int>(*w); tile.height = static_cast<int>(*h);
        tile.pixels.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            std::uint32_t pixel = 0;
            for (std::size_t digit = 0; digit < 8; ++digit) {
                const auto nibble = hexadecimal(encoded->get()[i * 8 + digit]);
                if (nibble < 0) return std::unexpected("A pattern tile contains invalid pixels");
                pixel = (pixel << 4U) | std::uint32_t(nibble);
            }
            tile.pixels.push_back(pixel);
        }
        entries.push_back({id_text->get(), name_text->get(), std::move(tile)});
    }
    if (auto valid = validate(entries); !valid) return std::unexpected(valid.error());
    return entries;
}

std::expected<std::string, std::string> encode(const Catalog& entries) {
    if (auto valid = validate(entries); !valid) return std::unexpected(valid.error());
    constexpr std::string_view digits = "0123456789abcdef";
    Value::Array values;
    values.reserve(entries.size());
    for (const auto& entry : entries) {
        std::string pixels;
        pixels.reserve(entry.tile.pixels.size() * 8);
        for (const auto pixel : entry.tile.pixels)
            for (int shift = 28; shift >= 0; shift -= 4) pixels.push_back(digits[(pixel >> shift) & 15U]);
        values.emplace_back(Value::Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"width", Value(std::uint64_t(entry.tile.width))}, {"height", Value(std::uint64_t(entry.tile.height))},
            {"pixels", Value(std::move(pixels))}});
    }
    auto bytes = ii::json::stringify(Value(Value::Object{
        {"version", Value(std::uint64_t{1})}, {"entries", Value(std::move(values))}}),
        {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!bytes) return std::unexpected("The pattern catalog cannot be encoded within its size limit");
    return *std::move(bytes);
}
} // namespace

std::expected<std::string, std::string>
encode_pattern_preset_catalog(const std::vector<StoredPatternPreset>& entries) {
    try { return encode(entries); }
    catch (const std::exception& error) { return std::unexpected(error.what()); }
}

std::expected<PatternPresetStoreSnapshot, std::string>
execute_pattern_preset_store(const PatternPresetStoreRequest& request) {
    try {
        if (request.store.empty() || !request.store.is_absolute())
            return std::unexpected("An absolute pattern catalog path is required");
        if (request.operation == PatternPresetStoreOperation::read) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(request.store, error);
            if (error == std::errc::no_such_file_or_directory ||
                (!error && status.type() == std::filesystem::file_type::not_found))
                return PatternPresetStoreSnapshot{};
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("The pattern catalog is not a regular file");
            auto bytes = iiFileProvider::native::File::read(request.store, maximum_bytes);
            auto entries = decode(bytes);
            if (!entries) return std::unexpected(entries.error());
            return PatternPresetStoreSnapshot{std::move(*entries), std::move(bytes)};
        }
        if (request.operation != PatternPresetStoreOperation::write)
            return std::unexpected("The pattern catalog operation is unsupported");
        if (request.original && !decode(*request.original))
            return std::unexpected("The previous pattern catalog is invalid");
        auto bytes = encode(request.entries);
        if (!bytes) return std::unexpected(bytes.error());
        // Allocate the complete response before the checked file commit so a
        // failed allocation cannot leave caller state behind the new file.
        PatternPresetStoreSnapshot saved{request.entries, *bytes};
        if (request.original) iiFileProvider::native::File::update(request.store, *request.original, *bytes);
        else iiFileProvider::native::File::create(request.store, *bytes);
        return std::move(saved);
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

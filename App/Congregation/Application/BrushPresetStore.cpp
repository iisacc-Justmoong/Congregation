#include "BrushPresetStore.h"
#include "Tools/BrushLimits.h"

#include <iiFileProvider>
#include <iiJson>
#include <Brush/BrushPresetSerializer.h>
#include <Brush/BrushResolve.h>
#include <iiPresetManager>
#include <cstdint>
#include <exception>
#include <limits>
#include <system_error>
#include <utility>

namespace congregation::native {
namespace {
using ii::json::Value;
using Catalog = std::vector<StoredBrushPreset>;
constexpr std::size_t maximum_bytes = 64U * 1024U * 1024U;
constexpr std::size_t maximum_entries = 128;

// The metadata module decides identity and same-kind name conflicts; paint
// settings remain the paint engine's responsibility. Only captured, single
// raster tips are accepted by this version of the application catalog.
std::expected<void, std::string> validate(const Catalog& entries) {
    if (entries.size() > maximum_entries) return std::unexpected("The brush catalog is full");
    std::vector<ii::preset::Preset> catalog;
    for (const auto& entry : entries) {
        const auto& tip = entry.preset.tip;
        if (tip.width <= 0 || tip.height <= 0 || tip.width > static_cast<int>(sampled_brush_tip_maximum) ||
            tip.height > static_cast<int>(sampled_brush_tip_maximum) ||
            std::size_t(tip.width) * std::size_t(tip.height) != tip.mask.size() ||
            !entry.preset.tipSequence.tips.empty() || entry.preset.size <= 0 || entry.preset.density <= 0 ||
            entry.preset.name.find_first_not_of(" \t\r\n") == std::string::npos ||
            !validateBrushPreset(entry.preset).empty())
            return std::unexpected("The sampled brush preset is invalid");
        ii::preset::DefineRequest request{entry.id, ii::preset::Kind::brush, entry.preset.name,
                                          "Brushes", entry.id};
        auto proposal = ii::preset::define(catalog, request);
        if (proposal.error != ii::preset::Error::none)
            return std::unexpected(proposal.message);
        catalog = std::move(proposal.catalog);
    }
    return {};
}

// iiJson can represent integral values in signed or unsigned storage.
bool version_one(const Value& value) {
    if (const auto* number = std::get_if<std::uint64_t>(&value.storage())) return *number == 1;
    if (const auto* number = std::get_if<std::int64_t>(&value.storage())) return *number == 1;
    return false;
}

std::expected<Catalog, std::string> decode(std::string_view bytes) {
    auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!parsed) return std::unexpected("The brush catalog is not valid JSON");
    const auto object = parsed->get<Value::Object>();
    if (!object || object->get().size() != 2) return std::unexpected("The brush catalog schema is unsupported");
    const auto version = parsed->find("version"), values = parsed->find("entries");
    if (!version || !values || !version_one(version->get()))
        return std::unexpected("The brush catalog version is unsupported");
    const auto list = values->get().get<Value::Array>();
    if (!list || list->get().size() > maximum_entries)
        return std::unexpected("The brush catalog list is invalid");
    Catalog entries;
    entries.reserve(list->get().size());
    for (const auto& value : list->get()) {
        const auto record = value.get<Value::Object>();
        const auto id = value.find("id"), payload = value.find("payload");
        if (!record || record->get().size() != 2 || !id || !payload)
            return std::unexpected("A brush catalog entry is incomplete");
        const auto id_text = id->get().get<std::string>();
        const auto content = payload->get().get<std::string>();
        if (!id_text || !content || content->get().size() > maximum_bytes)
            return std::unexpected("A brush catalog entry has invalid values");
        auto read = readBrushPreset(content->get());
        if (!read.preset) return std::unexpected("A brush preset cannot be decoded");
        entries.push_back({id_text->get(), std::move(*read.preset)});
    }
    if (auto valid = validate(entries); !valid) return std::unexpected(valid.error());
    return entries;
}

std::expected<std::string, std::string> encode(const Catalog& entries) {
    if (auto valid = validate(entries); !valid) return std::unexpected(valid.error());
    Value::Array values;
    values.reserve(entries.size());
    std::size_t total = 0;
    for (const auto& entry : entries) {
        auto payload = serializeBrushPreset(entry.preset);
        if (payload.size() > maximum_bytes - total) return std::unexpected("The brush catalog exceeds its size limit");
        total += payload.size();
        values.emplace_back(Value::Object{{"id", Value(entry.id)}, {"payload", Value(std::move(payload))}});
    }
    auto bytes = ii::json::stringify(Value(Value::Object{
        {"version", Value(std::uint64_t{1})}, {"entries", Value(std::move(values))}}),
        {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!bytes) return std::unexpected("The brush catalog cannot be encoded within its size limit");
    return *std::move(bytes);
}
} // namespace

std::expected<std::string, std::string>
encode_brush_preset_catalog(const std::vector<StoredBrushPreset>& entries) {
    try { return encode(entries); }
    catch (const std::exception& error) { return std::unexpected(error.what()); }
}

std::expected<BrushPresetStoreSnapshot, std::string>
execute_brush_preset_store(const BrushPresetStoreRequest& request) {
    try {
        if (request.store.empty() || !request.store.is_absolute())
            return std::unexpected("An absolute brush catalog path is required");
        if (request.operation == BrushPresetStoreOperation::read) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(request.store, error);
            if (error == std::errc::no_such_file_or_directory ||
                (!error && status.type() == std::filesystem::file_type::not_found))
                return BrushPresetStoreSnapshot{};
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("The brush catalog is not a regular file");
            auto bytes = iiFileProvider::native::File::read(request.store, maximum_bytes);
            auto entries = decode(bytes);
            if (!entries) return std::unexpected(entries.error());
            return BrushPresetStoreSnapshot{std::move(*entries), std::move(bytes)};
        }
        if (request.operation != BrushPresetStoreOperation::write)
            return std::unexpected("The brush catalog operation is unsupported");
        if (request.original && !decode(*request.original))
            return std::unexpected("The previous brush catalog is invalid");
        auto bytes = encode(request.entries);
        if (!bytes) return std::unexpected(bytes.error());
        // Complete all allocations before the checked file publication. Once it
        // succeeds, the caller can move the returned snapshot without copying.
        BrushPresetStoreSnapshot saved{request.entries, *bytes};
        if (request.original)
            iiFileProvider::native::File::update(request.store, *request.original, *bytes);
        else
            iiFileProvider::native::File::create(request.store, *bytes);
        return std::move(saved);
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

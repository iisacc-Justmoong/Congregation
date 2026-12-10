#include "CustomShapePresetStore.h"

#include <iiFileProvider>
#include <iiJson>
#include <iiPresetManager>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
using ii::json::Value;
using Catalog = std::vector<StoredCustomShapePreset>;
constexpr auto maximum_catalog_bytes = CustomShapePresetLimits::catalog_bytes;
constexpr auto maximum_payload_bytes = CustomShapePresetLimits::payload_bytes;
constexpr auto maximum_entries = CustomShapePresetLimits::entries;
constexpr auto maximum_paths = CustomShapePresetLimits::paths;
constexpr auto maximum_commands = CustomShapePresetLimits::commands;

// Constrain all independent decoder allocations before consuming untrusted
// bytes, including representations which are not used by vector presets.
[[nodiscard]] SerializationLimits limits() noexcept {
    SerializationLimits value;
    value.maximumContainerBytes = maximum_payload_bytes;
    value.maximumEmbeddedCanvasDepth = 0; value.maximumEmbeddedCanvasBytes = 0;
    value.maximumTotalRasterPixels = 0; value.maximumTotalVectorPaths = maximum_paths;
    value.maximumTotalShapeNodes = maximum_commands; value.maximumTotalPathCommands = maximum_commands;
    value.maximumTotalKeyframes = 0; value.maximumTotalMotionKeyframes = 0;
    value.maximumTotalStringBytes = 16384; value.maximumStringBytes = 4096;
    value.maximumMetadataStringBytes = 0; value.maximumAssets = 1; value.maximumLayers = 1;
    value.maximumArtboards = 0; value.maximumFrames = 0; value.maximumRasterChunks = 0;
    value.maximumMetadataEntries = 0; value.maximumAudioAssets = 0; value.maximumAudioTracks = 0;
    value.maximumTotalAudioClips = 0; value.maximumTotalAudioSamples = 0; value.maximumTotalVideoFrames = 0;
    value.maximumSelectionChannels = 0; value.maximumLayerGroups = 0; value.maximumLayerLinks = 0;
    value.maximumSelectionTiles = 0; value.maximumSelectionDenseBytes = 0;
    value.maximumTimelineProjectBytes = 0; value.maximumTimelineMediaBytes = 0; value.maximumTimelineMediaAssets = 0;
    return value;
}

// Metadata policy stays in the shared preset module, independently from the
// application's private file representation and caller-owned vector data.
[[nodiscard]] std::expected<void, std::string> validate_catalog(const Catalog& entries) {
    if (entries.size() > maximum_entries) return std::unexpected("The shape catalog is full");
    std::vector<ii::preset::Preset> catalog;
    for (const auto& entry : entries) {
        if (entry.id.size() > 1024 || entry.name.size() > 1024 ||
            entry.name.find_first_not_of(" \t\r\n") == std::string::npos)
            return std::unexpected("The shape identity or name is invalid");
        ii::preset::DefineRequest request{entry.id, ii::preset::Kind::custom_shape,
                                           entry.name, "Shapes", entry.id};
        auto proposal = ii::preset::define(catalog, request);
        if (proposal.error != ii::preset::Error::none) return std::unexpected(proposal.message);
        catalog = std::move(proposal.catalog);
    }
    return {};
}

// Build an independent one-layer document and let the existing canvas codec
// preserve exact control points and Boolean expressions, never raster pixels.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
encode_shape(const CapturedCustomShape& shape) {
    if (shape.asset.paths.empty() || shape.asset.paths.size() > maximum_paths)
        return std::unexpected("The shape path budget is invalid");
    std::size_t commands = 0;
    for (const auto& path : shape.asset.paths) {
        if (path.commands.size() > maximum_commands - commands)
            return std::unexpected("The shape geometry exceeds its budget");
        commands += path.commands.size();
    }
    if (shape.asset.shape && shape.asset.shape->nodes.size() > maximum_commands - commands)
        return std::unexpected("The combined shape exceeds its budget");
    Document document;
    document.extent = shape.asset.viewport;
    document.assets.emplace_back(shape.asset);
    StaticVectorLayer layer{{"shape-layer", "Shape"}, StaticSource{shape.asset.id}};
    layer.properties.transform = shape.transform;
    document.layers.emplace_back(std::move(layer));
    if (!capture_custom_shape({document, "shape-layer", 0, maximum_paths, maximum_commands}))
        return std::unexpected("The shape geometry is invalid");
    auto encoded = encodeIisc(document, limits());
    if (!encoded.ok() || encoded.bytes.size() > maximum_payload_bytes)
        return std::unexpected("The shape cannot be encoded within its budget");
    return std::move(encoded.bytes);
}

[[nodiscard]] std::expected<CapturedCustomShape, std::string>
decode_shape(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > maximum_payload_bytes)
        return std::unexpected("The shape payload exceeds its budget");
    auto decoded = decodeIisc(bytes, limits());
    if (!decoded.ok()) return std::unexpected("The shape payload is invalid");
    const auto& d = decoded.document;
    if (d.assets.size() != 1 || d.layers.size() != 1 || !d.frames.empty() || !d.artboards.empty() ||
        !d.audioAssets.empty() || !d.audioTracks.empty() || !d.relations.empty() ||
        d.sequenceProject || !d.sequenceMedia.empty() || d.timeline.frameCount != 1)
        return std::unexpected("The shape payload contains unrelated document data");
    const auto* vector = std::get_if<VectorAsset>(&d.assets.front());
    const auto* layer = std::get_if<StaticVectorLayer>(&d.layers.front());
    if (!vector || !layer || vector->viewport != d.extent || !layer->properties.motion.empty() ||
        layer->properties.artboardId || layer->properties.frameRange)
        return std::unexpected("The shape payload does not contain one independent vector layer");
    auto captured = capture_custom_shape({d, layer->properties.id, 0, maximum_paths, maximum_commands});
    if (!captured) return std::unexpected(captured.error());
    return std::move(*captured);
}

[[nodiscard]] std::optional<std::uint64_t> unsigned_number(const Value& value) {
    if (const auto* n = std::get_if<std::uint64_t>(&value.storage())) return *n;
    if (const auto* n = std::get_if<std::int64_t>(&value.storage()); n && *n >= 0)
        return static_cast<std::uint64_t>(*n);
    return {};
}
[[nodiscard]] int hexadecimal(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

[[nodiscard]] std::expected<Catalog, std::string> decode(std::string_view bytes) {
    auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_catalog_bytes, .output_bytes = maximum_catalog_bytes});
    if (!parsed) return std::unexpected("The shape catalog is not valid JSON");
    const auto object = parsed->get<Value::Object>();
    const auto version = parsed->find("version"), values = parsed->find("entries");
    if (!object || object->get().size() != 2 || !version || !values ||
        unsigned_number(version->get()) != std::uint64_t{1})
        return std::unexpected("The shape catalog schema is unsupported");
    const auto list = values->get().get<Value::Array>();
    if (!list || list->get().size() > maximum_entries) return std::unexpected("The shape catalog list is invalid");
    Catalog entries;
    entries.reserve(list->get().size());
    for (const auto& value : list->get()) {
        const auto record = value.get<Value::Object>();
        const auto id = value.find("id"), name = value.find("name"), payload = value.find("iisc");
        if (!record || record->get().size() != 3 || !id || !name || !payload)
            return std::unexpected("A shape catalog entry is incomplete");
        const auto identity = id->get().get<std::string>(), title = name->get().get<std::string>(),
                   encoded = payload->get().get<std::string>();
        if (!identity || !title || !encoded || encoded->get().size() % 2 ||
            encoded->get().size() / 2 > maximum_payload_bytes)
            return std::unexpected("A shape payload has an invalid size");
        std::vector<std::uint8_t> data;
        data.reserve(encoded->get().size() / 2);
        for (std::size_t i = 0; i < encoded->get().size(); i += 2) {
            const auto high = hexadecimal(encoded->get()[i]), low = hexadecimal(encoded->get()[i + 1]);
            if (high < 0 || low < 0) return std::unexpected("A shape payload contains invalid bytes");
            data.push_back(static_cast<std::uint8_t>((high << 4) | low));
        }
        auto shape = decode_shape(data);
        if (!shape) return std::unexpected(shape.error());
        entries.push_back({identity->get(), title->get(), std::move(*shape)});
    }
    if (auto valid = validate_catalog(entries); !valid) return std::unexpected(valid.error());
    return entries;
}

[[nodiscard]] std::expected<std::string, std::string> encode(const Catalog& entries) {
    if (auto valid = validate_catalog(entries); !valid) return std::unexpected(valid.error());
    constexpr std::string_view digits = "0123456789abcdef";
    Value::Array values;
    values.reserve(entries.size());
    std::size_t total = 0;
    for (const auto& entry : entries) {
        auto bytes = encode_shape(entry.shape);
        if (!bytes) return std::unexpected(bytes.error());
        if (bytes->size() > (maximum_catalog_bytes - total) / 2)
            return std::unexpected("The shape catalog exceeds its budget");
        total += bytes->size() * 2;
        std::string payload;
        payload.reserve(bytes->size() * 2);
        for (const auto byte : *bytes) { payload.push_back(digits[byte >> 4]); payload.push_back(digits[byte & 15]); }
        values.emplace_back(Value::Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
                                           {"iisc", Value(std::move(payload))}});
    }
    auto bytes = ii::json::stringify(Value(Value::Object{{"version", Value(std::uint64_t{1})},
                                                         {"entries", Value(std::move(values))}}),
        {.input_bytes = maximum_catalog_bytes, .output_bytes = maximum_catalog_bytes});
    if (!bytes) return std::unexpected("The shape catalog cannot be encoded within its size limit");
    return *std::move(bytes);
}
} // namespace

std::expected<std::string, std::string>
encode_custom_shape_preset_catalog(const std::vector<StoredCustomShapePreset>& entries) {
    try { return encode(entries); }
    catch (const std::exception& error) { return std::unexpected(error.what()); }
}

std::expected<CustomShapePresetStoreSnapshot, std::string>
execute_custom_shape_preset_store(const CustomShapePresetStoreRequest& request) {
    try {
        if (request.store.empty() || !request.store.is_absolute())
            return std::unexpected("An absolute shape catalog path is required");
        if (request.operation == CustomShapePresetStoreOperation::read) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(request.store, error);
            if (error == std::errc::no_such_file_or_directory ||
                (!error && status.type() == std::filesystem::file_type::not_found))
                return CustomShapePresetStoreSnapshot{};
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("The shape catalog is not a regular file");
            auto bytes = iiFileProvider::native::File::read(request.store, maximum_catalog_bytes);
            auto entries = decode(bytes);
            if (!entries) return std::unexpected(entries.error());
            return CustomShapePresetStoreSnapshot{std::move(*entries), std::move(bytes)};
        }
        if (request.operation != CustomShapePresetStoreOperation::write)
            return std::unexpected("The shape catalog operation is unsupported");
        if (request.original && !decode(*request.original)) return std::unexpected("The previous shape catalog is invalid");
        auto bytes = encode(request.entries);
        if (!bytes) return std::unexpected(bytes.error());
        // Prepare the complete response before publishing any file change.
        CustomShapePresetStoreSnapshot saved{request.entries, *bytes};
        if (request.original) iiFileProvider::native::File::update(request.store, *request.original, *bytes);
        else iiFileProvider::native::File::create(request.store, *bytes);
        return std::move(saved);
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

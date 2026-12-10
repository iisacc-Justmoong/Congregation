#include "PixelRatioStore.h"

#include <iiFileProvider>
#include <iiJson>
#include <cstdint>
#include <exception>
#include <limits>
#include <system_error>
#include <utility>

namespace congregation::native {
namespace {
using ii::json::Value;
using Catalog = std::vector<PixelRatioEntry>;
constexpr std::size_t maximum_bytes = 1024 * 1024;

// The catalog operation validates both the stored entries and the caller's
// default definitions without modifying either. Its proposed reset is not
// published here; the caller decides when to replace its in-memory snapshot.
std::expected<void, std::string> validate(const Catalog& entries, const Catalog& defaults)
{
    PixelRatioRequest request;
    request.operation = PixelRatioOperation::reset_append;
    const auto result = execute_pixel_ratio_catalog(entries, defaults, request);
    if (!result) return std::unexpected(result.error());
    return {};
}

// iiJson may represent an integer using either signed or unsigned storage.
// Reject zero, overflow, fractional values and all other JSON types.
std::optional<std::uint32_t> positive_integer(const Value& value)
{
    const auto& storage = value.storage();
    if (const auto* number = std::get_if<std::uint64_t>(&storage)) {
        if (*number && *number <= std::numeric_limits<std::uint32_t>::max())
            return static_cast<std::uint32_t>(*number);
    }
    if (const auto* number = std::get_if<std::int64_t>(&storage)) {
        if (*number > 0 && static_cast<std::uint64_t>(*number) <= std::numeric_limits<std::uint32_t>::max())
            return static_cast<std::uint32_t>(*number);
    }
    return std::nullopt;
}

std::expected<Catalog, std::string> decode(std::string_view bytes, const Catalog& defaults)
{
    auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!parsed) return std::unexpected("The pixel ratio settings are not valid JSON");
    const auto object = parsed->get<Value::Object>();
    if (!object || object->get().size() != 2)
        return std::unexpected("The pixel ratio settings have an unsupported schema");
    const auto version = parsed->find("version"), values = parsed->find("entries");
    if (!version || !values || positive_integer(version->get()) != 1)
        return std::unexpected("The pixel ratio settings version is unsupported");
    const auto list = values->get().get<Value::Array>();
    if (!list) return std::unexpected("The pixel ratio settings list is invalid");
    Catalog entries;
    entries.reserve(list->get().size());
    for (const auto& value : list->get()) {
        const auto record = value.get<Value::Object>();
        if (!record || record->get().size() != 5)
            return std::unexpected("A pixel ratio preset has an unsupported schema");
        const auto id = value.find("id"), name = value.find("name"), numerator = value.find("numerator"),
                   denominator = value.find("denominator"), builtin = value.find("builtin");
        if (!id || !name || !numerator || !denominator || !builtin)
            return std::unexpected("A pixel ratio preset is incomplete");
        const auto id_text = id->get().get<std::string>(), name_text = name->get().get<std::string>();
        const auto flag = builtin->get().get<bool>();
        const auto top = positive_integer(numerator->get()), bottom = positive_integer(denominator->get());
        if (!id_text || !name_text || !flag || !top || !bottom)
            return std::unexpected("A pixel ratio preset has invalid values");
        entries.push_back({id_text->get(), name_text->get(), *top, *bottom, flag->get()});
    }
    if (auto valid = validate(entries, defaults); !valid) return std::unexpected(valid.error());
    return entries;
}

std::expected<std::string, std::string> encode(const Catalog& entries, const Catalog& defaults)
{
    if (auto valid = validate(entries, defaults); !valid) return std::unexpected(valid.error());
    Value::Array values;
    values.reserve(entries.size());
    for (const auto& entry : entries) {
        values.emplace_back(Value::Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"numerator", Value(std::uint64_t{entry.numerator})},
            {"denominator", Value(std::uint64_t{entry.denominator})}, {"builtin", Value(entry.builtin)}});
    }
    auto bytes = ii::json::stringify(Value(Value::Object{
        {"version", Value(std::uint64_t{1})}, {"entries", Value(std::move(values))}}),
        {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!bytes) return std::unexpected("The pixel ratio settings cannot be encoded");
    return *std::move(bytes);
}
} // namespace

std::expected<PixelRatioStoreSnapshot, std::string>
execute_pixel_ratio_store(const PixelRatioStoreRequest& request)
{
    try {
        if (request.store.empty() || !request.store.is_absolute())
            return std::unexpected("An absolute pixel ratio settings path is required");
        if (auto valid = validate(request.defaults, request.defaults); !valid)
            return std::unexpected(valid.error());
        if (request.operation == PixelRatioStoreOperation::read) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(request.store, error);
            if (error == std::errc::no_such_file_or_directory ||
                (!error && status.type() == std::filesystem::file_type::not_found))
                return PixelRatioStoreSnapshot{request.defaults, {}};
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("The pixel ratio settings are not a regular file");
            auto bytes = iiFileProvider::native::File::read(request.store, maximum_bytes);
            auto entries = decode(bytes, request.defaults);
            if (!entries) return std::unexpected(entries.error());
            return PixelRatioStoreSnapshot{std::move(*entries), std::move(bytes)};
        }
        if (request.operation != PixelRatioStoreOperation::write)
            return std::unexpected("Unsupported pixel ratio settings operation");
        if (request.original && !decode(*request.original, request.defaults))
            return std::unexpected("The previous pixel ratio settings are invalid");
        auto bytes = encode(request.entries, request.defaults);
        if (!bytes) return std::unexpected(bytes.error());
        // Prepare all owned response data before publishing the file so an
        // allocation failure cannot occur while copying the successful result.
        PixelRatioStoreSnapshot saved{request.entries, *bytes};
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

#include "RecentDocumentStore.h"

#include <iiFileProvider>
#include <iiJson>
#include <cstdint>
#include <exception>
#include <set>
#include <system_error>
#include <utility>

namespace congregation::native {
namespace {
using ii::json::Value;
constexpr std::size_t maximum_paths = 20;
constexpr std::size_t maximum_bytes = 1024 * 1024;

// UTF-8 is the interchange representation; path construction applies the
// host platform's absolute-path rules without touching the referenced file.
std::expected<void, std::string> validate_paths(const std::vector<std::string>& paths)
{
    if (paths.size() > maximum_paths) return std::unexpected("The recent document list is too long");
    std::set<std::string> unique;
    for (const auto& path : paths) {
        if (path.empty() || path.find('\0') != std::string::npos || !unique.insert(path).second)
            return std::unexpected("The recent document list contains an invalid or duplicate path");
        (void)Value(path); // iiJson validates UTF-8 independently of the host locale.
        const std::u8string utf8(reinterpret_cast<const char8_t*>(path.data()), path.size());
        if (!std::filesystem::path(utf8).is_absolute())
            return std::unexpected("Recent document paths must be absolute");
    }
    return {};
}

// Unknown schema versions and malformed stored values fail closed: a later
// writer may not discard data that this version of the product cannot read.
std::expected<std::vector<std::string>, std::string> decode(std::string_view bytes)
{
    auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!parsed) return std::unexpected("The recent document store is not valid JSON");
    const auto object = parsed->get<Value::Object>();
    if (!object || object->get().size() != 2)
        return std::unexpected("The recent document store has an unsupported schema");
    const auto version = parsed->find("version"), entries = parsed->find("paths");
    if (!version || !entries) return std::unexpected("The recent document store is incomplete");
    const auto& storage = version->get().storage();
    const auto* signed_version = std::get_if<std::int64_t>(&storage);
    const auto* unsigned_version = std::get_if<std::uint64_t>(&storage);
    if ((!signed_version || *signed_version != 1) && (!unsigned_version || *unsigned_version != 1))
        return std::unexpected("The recent document store version is unsupported");
    const auto list = entries->get().get<Value::Array>();
    if (!list || list->get().size() > maximum_paths)
        return std::unexpected("The recent document list is invalid");
    std::vector<std::string> paths;
    paths.reserve(list->get().size());
    for (const auto& value : list->get()) {
        const auto path = value.get<std::string>();
        if (!path) return std::unexpected("The recent document path is not text");
        paths.push_back(path->get());
    }
    if (auto valid = validate_paths(paths); !valid) return std::unexpected(valid.error());
    return paths;
}

std::expected<std::string, std::string> encode(const std::vector<std::string>& paths)
{
    if (auto valid = validate_paths(paths); !valid) return std::unexpected(valid.error());
    Value::Array values;
    values.reserve(paths.size());
    for (const auto& path : paths) values.emplace_back(path);
    auto encoded = ii::json::stringify(Value(Value::Object{
        {"version", Value(std::uint64_t{1})}, {"paths", Value(std::move(values))}}),
        {.input_bytes = maximum_bytes, .output_bytes = maximum_bytes});
    if (!encoded) return std::unexpected("The recent document list cannot be encoded");
    return *std::move(encoded);
}
} // namespace

std::expected<RecentStoreSnapshot, std::string> execute_recent_store(const RecentStoreRequest& request)
{
    try {
        if (request.store.empty() || !request.store.is_absolute())
            return std::unexpected("An absolute recent document store path is required");
        if (request.operation == RecentStoreOperation::read) {
            std::error_code error;
            const auto status = std::filesystem::symlink_status(request.store, error);
            if (error == std::errc::no_such_file_or_directory ||
                (!error && status.type() == std::filesystem::file_type::not_found))
                return RecentStoreSnapshot{};
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("The recent document store is not a regular file");
            auto bytes = iiFileProvider::native::File::read(request.store, maximum_bytes);
            auto paths = decode(bytes);
            if (!paths) return std::unexpected(paths.error());
            return RecentStoreSnapshot{std::move(*paths), std::move(bytes)};
        }
        if (request.operation != RecentStoreOperation::write)
            return std::unexpected("Unsupported recent document store operation");
        if (request.original && !decode(*request.original))
            return std::unexpected("The previous recent document store is invalid");
        auto bytes = encode(request.paths);
        if (!bytes) return std::unexpected(bytes.error());
        if (request.original)
            iiFileProvider::native::File::update(request.store, *request.original, *bytes);
        else
            iiFileProvider::native::File::create(request.store, *bytes);
        return RecentStoreSnapshot{request.paths, std::move(*bytes)};
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native

#include "SemanticModelResources.h"

#include <iiFileProvider>
#include <iiJson>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <set>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
constexpr std::size_t maximum_manifest_bytes = 64U * 1024U;
constexpr std::uint64_t maximum_model_dimension = 8192;
constexpr std::uint64_t maximum_model_threads = 64;

// These helpers borrow only the immutable parsed tree and never retain it.
const Value* field(const Value& object, std::string_view name) {
    auto result = object.find(name);
    return result ? &result->get() : nullptr;
}
std::optional<std::string> text(const Value* value) {
    if (!value) return std::nullopt;
    auto result = value->get<std::string>();
    return result ? std::optional<std::string>{result->get()} : std::nullopt;
}
std::optional<std::uint64_t> whole(const Value* value) {
    if (!value) return std::nullopt;
    if (auto number = std::get_if<std::uint64_t>(&value->storage())) return *number;
    if (auto number = std::get_if<std::int64_t>(&value->storage()); number && *number >= 0)
        return static_cast<std::uint64_t>(*number);
    return std::nullopt;
}
std::optional<double> number(const Value& value) {
    if (auto item = std::get_if<double>(&value.storage())) return *item;
    if (auto item = std::get_if<std::uint64_t>(&value.storage())) return static_cast<double>(*item);
    if (auto item = std::get_if<std::int64_t>(&value.storage())) return static_cast<double>(*item);
    return std::nullopt;
}
std::optional<std::array<float, 3>> triple(const Value* value, bool positive) {
    if (!value) return std::nullopt;
    auto array = value->get<Value::Array>();
    if (!array || array->get().size() != 3) return std::nullopt;
    std::array<float, 3> output{};
    for (std::size_t i = 0; i < output.size(); ++i) {
        auto item = number(array->get()[i]);
        if (!item || !std::isfinite(*item) || (positive && *item <= 0) ||
            std::abs(*item) > std::numeric_limits<float>::max()) return std::nullopt;
        output[i] = static_cast<float>(*item);
        if (positive && output[i] <= 0) return std::nullopt;
    }
    return output;
}
bool safe_name(std::string_view value, std::size_t maximum) {
    return !value.empty() && value.size() <= maximum && value != "." && value != ".." &&
        std::ranges::all_of(value, [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        });
}
bool valid_digest(std::string_view value) {
    return value.size() == 64 && std::ranges::all_of(value, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

// The parsed descriptor owns copies of every string and path. No model file
// is opened here, and malformed names cannot escape the supplied directory.
std::optional<SemanticModelDescriptor> descriptor(const Value& value, const Value& hashes,
                                                   const std::filesystem::path& directory) {
    auto graph = text(field(value, "parameters")), weights = text(field(value, "weights"));
    auto input = text(field(value, "input_blob")), output = text(field(value, "output_blob"));
    auto scaling = text(field(value, "input_scaling")), range = text(field(value, "output_scaling"));
    auto width = whole(field(value, "width")), height = whole(field(value, "height"));
    auto mean = triple(field(value, "mean"), false), deviation = triple(field(value, "standard_deviation"), true);
    if (!graph || !weights || !input || !output || !scaling || !range || !width || !height || !mean || !deviation ||
        !safe_name(*graph, 128) || !safe_name(*weights, 128) || *graph == *weights ||
        !safe_name(*input, 255) || !safe_name(*output, 255) || !*width || !*height ||
        *width > maximum_model_dimension || *height > maximum_model_dimension ||
        (*scaling != "byte_range" && *scaling != "maximum_channel") ||
        (*range != "unit_interval" && *range != "observed_range")) return std::nullopt;
    auto graph_hash = text(field(hashes, *graph)), weights_hash = text(field(hashes, *weights));
    if (!graph_hash || !weights_hash || !valid_digest(*graph_hash) || !valid_digest(*weights_hash))
        return std::nullopt;
    return SemanticModelDescriptor{directory / *graph, directory / *weights, *graph_hash, *weights_hash,
        *input, *output, static_cast<std::uint32_t>(*width), static_cast<std::uint32_t>(*height), *mean, *deviation,
        *scaling == "byte_range" ? SemanticModelInputScaling::byte_range : SemanticModelInputScaling::maximum_channel,
        *range == "unit_interval" ? SemanticModelOutputScaling::unit_interval : SemanticModelOutputScaling::observed_range};
}
} // namespace

std::expected<SemanticModelResources, std::string>
parse_semantic_model_manifest(std::string_view bytes, const std::filesystem::path& directory) {
    if (!directory.is_absolute() || bytes.empty() || bytes.size() > maximum_manifest_bytes)
        return std::unexpected("The semantic model manifest location or size is invalid");
    try {
        auto parsed = ii::json::parse(bytes, {.input_bytes = maximum_manifest_bytes, .output_bytes = maximum_manifest_bytes});
        if (!parsed || whole(field(*parsed, "schema")) != 1 || text(field(*parsed, "runtime")) != "ncnn-cpu")
            return std::unexpected("The semantic model manifest schema is invalid");
        auto threads = whole(field(*parsed, "threads"));
        const auto* background = field(*parsed, "transparent_background");
        const auto* subject = field(*parsed, "subject");
        const auto* sky = field(*parsed, "sky");
        const auto* hashes = field(*parsed, "sha256");
        if (!threads || !*threads || *threads > maximum_model_threads || !background || !subject || !sky || !hashes)
            return std::unexpected("The semantic model manifest is incomplete");
        auto colors = background->get<Value::Array>();
        if (!colors || colors->get().size() != 3) return std::unexpected("The transparent background is invalid");
        std::array<std::uint8_t, 3> rgb{};
        for (std::size_t i = 0; i < rgb.size(); ++i) {
            auto value = whole(&colors->get()[i]);
            if (!value || *value > 255) return std::unexpected("The transparent background is invalid");
            rgb[i] = static_cast<std::uint8_t>(*value);
        }
        auto one = descriptor(*subject, *hashes, directory), two = descriptor(*sky, *hashes, directory);
        if (!one || !two || std::set<std::filesystem::path>{one->parameters, one->weights,
                two->parameters, two->weights}.size() != 4)
            return std::unexpected("The semantic model descriptors are invalid");
        return SemanticModelResources{std::move(*one), std::move(*two), static_cast<unsigned>(*threads), rgb};
    } catch (const std::exception&) {
        return std::unexpected("The semantic model manifest could not be parsed");
    }
}

std::expected<SemanticModelResources, std::string>
load_semantic_model_resources(const std::filesystem::path& directory, std::size_t maximum_model_bytes) {
    if (!directory.is_absolute() || !maximum_model_bytes)
        return std::unexpected("The semantic model location or work limit is invalid");
    try {
        const auto bytes = iiFileProvider::native::File::read(directory / "models.json", maximum_manifest_bytes);
        auto models = parse_semantic_model_manifest(bytes, directory);
        if (!models) return std::unexpected(models.error());
        auto remaining = maximum_model_bytes;
        for (const auto* model : {&models->subject, &models->sky}) {
            for (const auto& [path, expected] : {std::pair{&model->parameters, &model->parameter_sha256},
                                                 std::pair{&model->weights, &model->weights_sha256}}) {
                const auto content = iiFileProvider::native::File::read(*path, remaining);
                if (content.empty() || content.size() > remaining || iiFileProvider::native::sha256(content) != *expected)
                    return std::unexpected("A semantic model file is corrupt or exceeds its work limit");
                remaining -= content.size();
            }
        }
        return models;
    } catch (const std::exception&) {
        return std::unexpected("The semantic model resources could not be read");
    }
}

} // namespace congregation::native

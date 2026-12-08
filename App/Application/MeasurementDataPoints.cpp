#include "MeasurementDataPoints.h"

#include <Document/Document.h>
#include <iiFileProvider>
#include <iiJson>
#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <set>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
constexpr std::size_t maximum_bytes = 1024 * 1024;
constexpr std::size_t maximum_entries = 128;
constexpr std::size_t maximum_points = 128;

// The existing calibration text contract supplies bounded printable UTF-8.
bool valid_text(const std::string& text) {
    return iiSharedCanvas::validMeasurementScale({1., 1., text});
}
bool valid_points(const std::vector<std::string>& points) {
    if (points.size() > maximum_points) return false;
    std::set<std::string> unique;
    for (const auto& point : points)
        if (!valid_text(point) || !unique.insert(point).second) return false;
    return true;
}
bool valid_state(const MeasurementDataPointSession& state) {
    if (state.entries.size() > maximum_entries) return false;
    std::set<std::string> ids, names;
    for (const auto& entry : state.entries)
        if (!valid_text(entry.id) || !valid_text(entry.name) || !valid_points(entry.points) ||
            !ids.insert(entry.id).second || !names.insert(entry.name).second) return false;
    if (state.selected_points && !valid_points(*state.selected_points)) return false;
    if (state.selected_preset) {
        const auto found = std::ranges::find(state.entries, *state.selected_preset, &MeasurementDataPointPreset::id);
        if (found == state.entries.end() || !state.selected_points || found->points != *state.selected_points)
            return false;
    }
    return true;
}
bool is_null(const Value& value) { return std::holds_alternative<std::monostate>(value.storage()); }
bool is_version_one(const Value& value) {
    return std::visit([](const auto& item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) return item == 1;
        return false;
    }, value.storage());
}
std::optional<std::vector<std::string>> read_points(const Value& value) {
    const auto values = value.get<Value::Array>();
    if (!values || values->get().size() > maximum_points) return std::nullopt;
    std::vector<std::string> result;
    result.reserve(values->get().size());
    for (const auto& item : values->get()) {
        const auto text = item.get<std::string>();
        if (!text) return std::nullopt;
        result.push_back(text->get());
    }
    if (!valid_points(result)) return std::nullopt;
    return result;
}
Value points_value(const std::vector<std::string>& points) {
    Value::Array result; result.reserve(points.size());
    for (const auto& point : points) result.emplace_back(point);
    return Value(std::move(result));
}
std::expected<MeasurementDataPointSession, std::string> decode(const std::string& bytes) {
    const auto parsed = ii::json::parse(bytes, {.input_bytes=maximum_bytes, .output_bytes=maximum_bytes});
    if (!parsed) return std::unexpected("Measurement data point settings are not valid JSON");
    const auto object = parsed->get<Value::Object>();
    const auto version = parsed->find("version"), entries = parsed->find("entries"),
               points = parsed->find("selected_points"), selected = parsed->find("selected_preset");
    if (!object || object->get().size()!=4 || !version || !is_version_one(version->get()) ||
        !entries || !points || !selected) return std::unexpected("Unsupported measurement data point settings");
    const auto list = entries->get().get<Value::Array>();
    if (!list || list->get().size()>maximum_entries) return std::unexpected("Invalid data point preset list");
    MeasurementDataPointSession result;
    result.entries.reserve(list->get().size());
    for (const auto& record : list->get()) {
        const auto fields = record.get<Value::Object>();
        const auto id = record.find("id"), name = record.find("name"), point_values = record.find("points");
        if (!fields || fields->get().size()!=3 || !id || !name || !point_values)
            return std::unexpected("Invalid data point preset");
        const auto identity = id->get().get<std::string>(), label = name->get().get<std::string>();
        auto items = read_points(point_values->get());
        if (!identity || !label || !items) return std::unexpected("Invalid data point preset values");
        result.entries.push_back({identity->get(), label->get(), std::move(*items)});
    }
    if (!is_null(points->get())) {
        auto items = read_points(points->get());
        if (!items) return std::unexpected("Invalid selected data points");
        result.selected_points = std::move(*items);
    }
    if (!is_null(selected->get())) {
        const auto identity = selected->get().get<std::string>();
        if (!identity) return std::unexpected("Invalid selected data point preset");
        result.selected_preset = identity->get();
    }
    if (!valid_state(result)) return std::unexpected("Invalid or duplicate data point presets");
    return result;
}
std::expected<std::string, std::string> encode(const MeasurementDataPointSession& state) {
    if (!valid_state(state)) return std::unexpected("Invalid or duplicate data point presets");
    Value::Array entries; entries.reserve(state.entries.size());
    for (const auto& preset : state.entries)
        entries.emplace_back(Value::Object{{"id",Value(preset.id)}, {"name",Value(preset.name)},
                                           {"points",points_value(preset.points)}});
    auto bytes = ii::json::stringify(Value(Value::Object{
        {"version",Value(1u)}, {"entries",Value(std::move(entries))},
        {"selected_points",state.selected_points ? points_value(*state.selected_points) : Value(nullptr)},
        {"selected_preset",state.selected_preset ? Value(*state.selected_preset) : Value(nullptr)}}),
        {.input_bytes=maximum_bytes, .output_bytes=maximum_bytes});
    if (!bytes) return std::unexpected("Cannot encode measurement data point settings");
    return std::move(*bytes);
}
} // namespace

std::expected<void, std::string> execute_measurement_data_points(
        MeasurementDataPointSession& state, const MeasurementDataPointRequest& request) {
    try {
        if (state.path.empty() || !state.path.is_absolute())
            return std::unexpected("An absolute measurement data point settings path is required");
        if (state.generation == std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("Measurement data point generation is exhausted");
        if (request.operation == MeasurementDataPointOperation::load) {
            std::error_code error; const auto status=std::filesystem::symlink_status(state.path,error);
            if (error==std::errc::no_such_file_or_directory ||
                (!error && status.type()==std::filesystem::file_type::not_found)) {
                state.entries.clear(); state.selected_points.reset(); state.selected_preset.reset();
                state.original.reset(); ++state.generation; state.loaded=true; return {};
            }
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("Measurement data point settings are not a regular file");
            auto bytes=iiFileProvider::native::File::read(state.path,maximum_bytes);
            auto decoded=decode(bytes); if (!decoded) return std::unexpected(decoded.error());
            state.entries=std::move(decoded->entries); state.selected_points=std::move(decoded->selected_points);
            state.selected_preset=std::move(decoded->selected_preset); state.original=std::move(bytes);
            ++state.generation; state.loaded=true; return {};
        }
        if (!state.loaded || request.expected_generation!=state.generation)
            return std::unexpected("The data point preset list changed; request the operation again");
        auto next=state;
        switch (request.operation) {
        case MeasurementDataPointOperation::define:
            next.entries.push_back(request.preset); break;
        case MeasurementDataPointOperation::erase: {
            const auto found=std::ranges::find(next.entries,request.preset.id,&MeasurementDataPointPreset::id);
            if (found==next.entries.end()) return std::unexpected("The data point preset does not exist");
            next.entries.erase(found);
            if (next.selected_preset==request.preset.id) next.selected_preset.reset();
            break;
        }
        case MeasurementDataPointOperation::select: {
            const auto found=std::ranges::find(next.entries,request.preset.id,&MeasurementDataPointPreset::id);
            if (found==next.entries.end()) return std::unexpected("The data point preset does not exist");
            next.selected_points=found->points; next.selected_preset=found->id; break;
        }
        case MeasurementDataPointOperation::select_all:
            next.selected_points.reset(); next.selected_preset.reset(); break;
        default: return std::unexpected("Unknown measurement data point operation");
        }
        if (next.entries==state.entries && next.selected_points==state.selected_points &&
            next.selected_preset==state.selected_preset) {
            // A repeated selection must not report success from a stale
            // snapshot after another settings owner has committed a change.
            std::error_code error; const auto status=std::filesystem::symlink_status(state.path,error);
            const bool missing=error==std::errc::no_such_file_or_directory ||
                (!error && status.type()==std::filesystem::file_type::not_found);
            if (state.original) {
                if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status) ||
                    iiFileProvider::native::File::read(state.path,maximum_bytes)!=*state.original)
                    return std::unexpected("The data point settings changed; reload before selecting");
            } else if (!missing) return std::unexpected("The data point settings changed; reload before selecting");
            return {};
        }
        auto bytes=encode(next); if (!bytes) return std::unexpected(bytes.error());
        auto saved=*bytes;
        if (state.original) iiFileProvider::native::File::update(state.path,*state.original,*bytes);
        else iiFileProvider::native::File::create(state.path,*bytes);
        state.entries=std::move(next.entries); state.selected_points=std::move(next.selected_points);
        state.selected_preset=std::move(next.selected_preset); state.original=std::move(saved); ++state.generation;
        return {};
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

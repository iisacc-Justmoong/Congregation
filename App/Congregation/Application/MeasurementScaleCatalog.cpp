#include "MeasurementScaleCatalog.h"
#include <iiFileProvider>
#include <iiJson>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <system_error>
#include <type_traits>
#include <utility>

namespace congregation::native {
namespace {
using ii::json::Value;
using Catalog=std::vector<MeasurementScalePreset>;
constexpr std::size_t maximum_bytes=1024*1024,maximum_entries=128;

// Names use the same bounded, printable UTF-8 contract as calibration units.
bool valid_text(const std::string& value) {
    return iiSharedCanvas::validMeasurementScale({1.,1.,value});
}
bool valid_catalog(const Catalog& entries) {
    if (entries.size()>maximum_entries) return false;
    std::set<std::string> ids,names;
    for (const auto& entry:entries)
        if (!valid_text(entry.id) || !valid_text(entry.name) ||
            !iiSharedCanvas::validMeasurementScale(entry.scale) ||
            !ids.insert(entry.id).second || !names.insert(entry.name).second) return false;
    return true;
}
std::optional<double> numeric(const Value& value) {
    return std::visit([](const auto& item)->std::optional<double> {
        using T=std::decay_t<decltype(item)>;
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T,bool>) {
            const auto number=static_cast<double>(item);
            if (std::isfinite(number)) return number;
        }
        return std::nullopt;
    },value.storage());
}
std::expected<Catalog,std::string> decode(const std::string& bytes) {
    const auto parsed=ii::json::parse(bytes,{.input_bytes=maximum_bytes,.output_bytes=maximum_bytes});
    if (!parsed) return std::unexpected("Measurement scale settings are not valid JSON");
    const auto object=parsed->get<Value::Object>();
    const auto version=parsed->find("version"), entries=parsed->find("entries");
    if (!object || object->get().size()!=2 || !version || numeric(version->get())!=1. || !entries)
        return std::unexpected("Unsupported measurement scale settings");
    const auto list=entries->get().get<Value::Array>();
    if (!list || list->get().size()>maximum_entries) return std::unexpected("Invalid measurement scale list");
    Catalog result;result.reserve(list->get().size());
    for (const auto& record:list->get()) {
        const auto fields=record.get<Value::Object>();
        const auto id=record.find("id"),name=record.find("name"),pixel=record.find("pixel_length"),
            logical=record.find("logical_length"),unit=record.find("logical_unit");
        if (!fields || fields->get().size()!=5 || !id || !name || !pixel || !logical || !unit)
            return std::unexpected("Invalid measurement scale preset");
        const auto id_text=id->get().get<std::string>(),name_text=name->get().get<std::string>(),
            unit_text=unit->get().get<std::string>();
        const auto pixel_number=numeric(pixel->get()),logical_number=numeric(logical->get());
        if (!id_text || !name_text || !unit_text || !pixel_number || !logical_number)
            return std::unexpected("Invalid measurement scale values");
        result.push_back({id_text->get(),name_text->get(),{*pixel_number,*logical_number,unit_text->get()}});
    }
    if (!valid_catalog(result)) return std::unexpected("Invalid or duplicate measurement scale presets");
    return result;
}
std::expected<std::string,std::string> encode(const Catalog& entries) {
    if (!valid_catalog(entries)) return std::unexpected("Invalid or duplicate measurement scale presets");
    Value::Array rows;rows.reserve(entries.size());
    for (const auto& preset:entries) rows.emplace_back(Value::Object{
        {"id",Value(preset.id)},{"name",Value(preset.name)},
        {"pixel_length",Value(preset.scale.pixelLength)},{"logical_length",Value(preset.scale.logicalLength)},
        {"logical_unit",Value(preset.scale.logicalUnit)}});
    auto bytes=ii::json::stringify(Value(Value::Object{{"version",Value(1u)},{"entries",Value(std::move(rows))}}),
                                   {.input_bytes=maximum_bytes,.output_bytes=maximum_bytes});
    if (!bytes) return std::unexpected("Cannot encode measurement scale settings");
    return std::move(*bytes);
}
} // namespace

std::expected<void,std::string> execute_measurement_scale(MeasurementScaleSession& state,
                                                         const MeasurementScaleRequest& request) {
    try {
        if (state.path.empty() || !state.path.is_absolute())
            return std::unexpected("An absolute measurement scale settings path is required");
        if (state.generation==std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("Measurement scale generation is exhausted");
        if (request.operation==MeasurementScaleOperation::load) {
            std::error_code error;const auto status=std::filesystem::symlink_status(state.path,error);
            if (error==std::errc::no_such_file_or_directory ||
                (!error && status.type()==std::filesystem::file_type::not_found)) {
                state.entries.clear();state.original.reset();++state.generation;state.loaded=true;return {};
            }
            if (error || !std::filesystem::is_regular_file(status) || std::filesystem::is_symlink(status))
                return std::unexpected("Measurement scale settings are not a regular file");
            auto bytes=iiFileProvider::native::File::read(state.path,maximum_bytes);
            auto entries=decode(bytes);if (!entries) return std::unexpected(entries.error());
            state.entries=std::move(*entries);state.original=std::move(bytes);++state.generation;state.loaded=true;
            return {};
        }
        if (!state.loaded || request.expected_generation!=state.generation)
            return std::unexpected("The measurement scale list changed; request the operation again");
        auto next=state.entries;
        if (request.operation==MeasurementScaleOperation::define) next.push_back(request.preset);
        else if (request.operation==MeasurementScaleOperation::erase) {
            const auto found=std::ranges::find(next,request.preset.id,&MeasurementScalePreset::id);
            if (found==next.end()) return std::unexpected("The measurement scale preset does not exist");
            next.erase(found);
        } else return std::unexpected("Unknown measurement scale operation");
        auto bytes=encode(next);if (!bytes) return std::unexpected(bytes.error());
        auto saved=*bytes;
        if (state.original) iiFileProvider::native::File::update(state.path,*state.original,*bytes);
        else iiFileProvider::native::File::create(state.path,*bytes);
        state.entries=std::move(next);state.original=std::move(saved);++state.generation;
        return {};
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

#include "ShapeMergePolicy.h"
#include <iiJson>
#include <cmath>
#include <limits>
#include <optional>
#include <variant>

namespace congregation::native {
std::expected<iiSharedCanvas::ShapeMergeLimits,std::string_view> parse_shape_merge_policy(std::string_view bytes) {
    try {
        if (bytes.empty() || bytes.size()>65536) return std::unexpected("Invalid shape merge policy size");
        auto value=ii::json::parse(bytes,{.input_bytes=65536,.output_bytes=65536});
        if (!value) return std::unexpected("Invalid shape merge policy JSON");
        const auto object=value->get<ii::json::Value::Object>();
        if (!object || object->get().size()!=6) return std::unexpected("Unsupported shape merge policy schema");
        const auto integer=[&](std::string_view name)->std::optional<std::uint64_t> {
            const auto field=value->find(name);if (!field) return {};
            if (const auto* p=std::get_if<std::uint64_t>(&field->get().storage())) return *p;
            if (const auto* p=std::get_if<std::int64_t>(&field->get().storage());p && *p>=0) return std::uint64_t(*p);
            return {};
        };
        const auto tolerance=value->find("curve_tolerance");
        const auto number=[&]()->std::optional<double> {
            if (!tolerance) return {};
            if (const auto* p=std::get_if<double>(&tolerance->get().storage())) return *p;
            if (const auto* p=std::get_if<std::uint64_t>(&tolerance->get().storage())) return double(*p);
            if (const auto* p=std::get_if<std::int64_t>(&tolerance->get().storage())) return double(*p);
            return {};
        }();
        const auto segments=integer("maximum_segments"),nodes=integer("maximum_nodes"),work=integer("maximum_overlay_work"),
            depth=integer("maximum_subdivision_depth");
        if (integer("version")!=1 || !number || !std::isfinite(*number) || *number<=0 || *number>1 ||
            !segments || !*segments || *segments>std::numeric_limits<std::size_t>::max() ||
            !nodes || !*nodes || *nodes>4096 || !work || !*work || !depth || !*depth || *depth>32)
            return std::unexpected("Invalid shape merge precision or work limits");
        return iiSharedCanvas::ShapeMergeLimits{*number,std::size_t(*segments),std::size_t(*nodes),*work,std::uint32_t(*depth)};
    } catch (...) {return std::unexpected("Cannot parse shape merge policy");}
}
} // namespace congregation::native

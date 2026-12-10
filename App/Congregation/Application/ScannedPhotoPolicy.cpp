#include "ScannedPhotoPolicy.h"
#include <Canvas/CanvasDefinition.h>
#include <iiJson>
#include <cmath>
#include <limits>
#include <new>
#include <optional>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;

// JSON distinguishes integer and floating values. No lossy conversion is
// permitted for counts; numeric policy fractions may use either representation.
std::optional<std::uint64_t> whole(const Value& value) {
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::int64_t>(&value.storage());p && *p>=0) return std::uint64_t(*p);
    return std::nullopt;
}
std::optional<double> number(const Value& value) {
    if (const auto* p=std::get_if<double>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return double(*p);
    if (const auto* p=std::get_if<std::int64_t>(&value.storage())) return double(*p);
    return std::nullopt;
}
}

std::expected<ScannedPhotoLimits,std::string_view> parse_scanned_photo_policy(std::string_view bytes) {
    constexpr std::size_t maximum_input=64*1024;
    if (bytes.empty() || bytes.size()>maximum_input) return std::unexpected("Invalid scan policy size");
    try {
        auto parsed=ii::json::parse(bytes,{.input_bytes=maximum_input,.output_bytes=maximum_input});
        if (!parsed) return std::unexpected("Invalid scan policy JSON");
        auto object=parsed->get<Value::Object>();
        if (!object || object->get().size()!=10) return std::unexpected("Unsupported scan policy schema");
        const auto version=parsed->find("version"),background=parsed->find("background_tolerance"),
            rectangularity=parsed->find("minimum_rectangularity"),component=parsed->find("minimum_component_pixels"),
            pixels=parsed->find("maximum_pixels"),photos=parsed->find("maximum_photos"),
            boundary=parsed->find("maximum_boundary_points"),geometry=parsed->find("maximum_geometry_comparisons"),
            output=parsed->find("maximum_output_pixels"),render=parsed->find("maximum_render_bytes");
        if (!version || !background || !rectangularity || !component || !pixels || !photos || !boundary ||
            !geometry || !output || !render || whole(version->get())!=1)
            return std::unexpected("Incomplete or unsupported scan policy");
        const auto tolerance=number(background->get()),fit=number(rectangularity->get());
        const auto min_pixels=whole(component->get()),max_pixels=whole(pixels->get()),max_photos=whole(photos->get()),
            max_boundary=whole(boundary->get()),max_geometry=whole(geometry->get()),
            max_output=whole(output->get()),max_render=whole(render->get());
        constexpr auto size_limit=std::numeric_limits<std::size_t>::max();
        if (!tolerance || !fit || !std::isfinite(*tolerance) || !std::isfinite(*fit) ||
            *tolerance<0 || *tolerance>1 || *fit<=0 || *fit>1 ||
            !min_pixels || !max_pixels || !max_photos || !max_boundary || !max_geometry || !max_output || !max_render ||
            !*min_pixels || !*max_pixels || *min_pixels>*max_pixels || *max_pixels>CanvasMaximumPixels ||
            !*max_photos || *max_photos>*max_pixels || !*max_boundary || !*max_geometry || !*max_output ||
            *max_output>CanvasMaximumPixels || *max_render/sizeof(std::uint32_t)<*max_pixels ||
            *min_pixels>size_limit || *max_pixels>size_limit || *max_photos>size_limit || *max_boundary>size_limit ||
            *max_geometry>size_limit || *max_output>size_limit)
            return std::unexpected("Invalid scan policy values or work limits");
        return ScannedPhotoLimits{*tolerance,*fit,std::size_t(*min_pixels),std::size_t(*max_pixels),
            std::size_t(*max_photos),std::size_t(*max_boundary),std::size_t(*max_geometry),
            std::size_t(*max_output),*max_render};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to parse scan policy");
    } catch (...) {
        return std::unexpected("Cannot parse scan policy");
    }
}
} // namespace congregation::native

#include "Scene3DMeshPresets.h"
#include <iiJson>
#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <new>
#include <numbers>
#include <optional>
#include <set>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
std::optional<double> number(const Value& value) {
    if (const auto* n=std::get_if<double>(&value.storage());n && std::isfinite(*n)) return *n;
    if (const auto* n=std::get_if<std::uint64_t>(&value.storage())) return double(*n);
    if (const auto* n=std::get_if<std::int64_t>(&value.storage())) return double(*n);
    return {};
}
std::optional<std::uint32_t> integer(const Value& object,std::string_view key) {
    const auto field=object.find(key);if (!field) return {};
    if (const auto* n=std::get_if<std::uint64_t>(&field->get().storage());n && *n<=std::numeric_limits<std::uint32_t>::max())
        return static_cast<std::uint32_t>(*n);
    if (const auto* n=std::get_if<std::int64_t>(&field->get().storage());n && *n>=0 &&
        std::uint64_t(*n)<=std::numeric_limits<std::uint32_t>::max()) return static_cast<std::uint32_t>(*n);
    return {};
}
std::optional<std::string> string(const Value& object,std::string_view key) {
    const auto field=object.find(key);if (!field) return {};
    const auto value=field->get().get<std::string>();return value ? std::optional<std::string>{value->get()} : std::nullopt;
}
std::optional<double> real(const Value& object,std::string_view key) {
    const auto field=object.find(key);return field ? number(field->get()) : std::nullopt;
}
std::optional<std::array<double,3>> triple(const Value& value) {
    const auto array=value.get<Value::Array>();
    if (!array || array->get().size()!=3) return {};
    std::array<double,3> result{};
    for (std::size_t i=0;i<3;++i) {const auto n=number(array->get()[i]);if (!n) return {};result[i]=*n;}
    return result;
}
}

std::expected<std::vector<Scene3DMeshPreset>,std::string> parse_scene_3d_mesh_presets(std::string_view bytes) try {
    constexpr std::size_t maximum_bytes=64*1024,maximum_presets=128,maximum_profile_points=1024;
    if (bytes.empty() || bytes.size()>maximum_bytes) return std::unexpected("Invalid mesh preset resource size");
    auto root=ii::json::parse(bytes,{.input_bytes=maximum_bytes,.output_bytes=maximum_bytes});
    if (!root || integer(*root,"version")!=1) return std::unexpected("Invalid mesh preset resource");
    const auto field=root->find("presets");const auto entries=field ? field->get().get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!entries || entries->get().empty() || entries->get().size()>maximum_presets)
        return std::unexpected("Invalid mesh preset count");
    std::vector<Scene3DMeshPreset> result;result.reserve(entries->get().size());std::set<std::string> ids;
    for (const auto& entry:entries->get()) {
        const auto id=string(entry,"id"),title=string(entry,"title"),kind=string(entry,"kind");
        if (!id || id->empty() || id->size()>64 || !title || title->empty() || title->size()>128 || !kind ||
            !std::ranges::all_of(*id,[](unsigned char c){return (c>='a'&&c<='z') || (c>='0'&&c<='9') || c=='-';}) ||
            !ids.insert(*id).second) return std::unexpected("Invalid or duplicate mesh preset identity");
        Scene3DMeshPreset preset;preset.id=*id;preset.title=*title;
        if (*kind=="depth") {
            preset.kind=Scene3DMeshKind::depth;
            const auto projection=string(entry,"projection");
            const auto columns=integer(entry,"horizontal_segments"),rows=integer(entry,"vertical_segments");
            const auto width=real(entry,"width_metres"),height=real(entry,"height_metres"),depth=real(entry,"depth_metres"),
                radius=real(entry,"base_radius_metres"),thickness=real(entry,"thickness_metres");
            if (!projection || !columns || !rows || !*columns || !*rows || *columns>4096 || *rows>4096 ||
                !width || !height || !depth || !radius || !thickness || *width<=0 || *height<=0 || *depth<0 || *radius<=0 || *thickness<=0)
                return std::unexpected("Invalid depth mesh preset");
            using Projection=ii::visual::geometry::DepthMeshProjection;
            if (*projection=="plane") preset.depth.projection=Projection::plane;
            else if (*projection=="two-sided-plane") preset.depth.projection=Projection::two_sided_plane;
            else if (*projection=="cylinder") preset.depth.projection=Projection::cylinder;
            else if (*projection=="sphere") preset.depth.projection=Projection::sphere;
            else if (*projection=="solid") preset.depth.projection=Projection::solid;
            else if (*projection=="two-sided-solid") preset.depth.projection=Projection::two_sided_solid;
            else return std::unexpected("Unknown depth mesh projection");
            if ((preset.depth.projection==Projection::cylinder || preset.depth.projection==Projection::sphere) && *columns<3)
                return std::unexpected("A curved depth mesh needs at least three horizontal segments");
            if (preset.depth.projection==Projection::sphere && *rows<2)
                return std::unexpected("A spherical depth mesh needs at least two vertical segments");
            preset.depth.horizontal_segments=*columns;preset.depth.vertical_segments=*rows;
            preset.depth.width_metres=*width;preset.depth.height_metres=*height;preset.depth.depth_metres=*depth;
            preset.depth.base_radius_metres=*radius;preset.depth.thickness_metres=*thickness;
        } else if (*kind=="box") {
            preset.kind=Scene3DMeshKind::box;
            const auto size=entry.find("half_size");const auto dimensions=size ? triple(size->get()) : std::nullopt;
            const auto wrap=entry.find("cross_layout");const auto boolean=wrap ? wrap->get().get<bool>() : std::unexpected(ii::json::ValueError{});
            if (!dimensions || !boolean || std::ranges::any_of(*dimensions,[](double x){return x<=0;}))
                return std::unexpected("Invalid box preset");
            preset.half_size=*dimensions;preset.cross_layout=boolean->get();
        } else {
            const auto segments=integer(entry,"radial_segments");
            if (!segments || *segments<3 || *segments>4096) return std::unexpected("Invalid radial segment count");
            preset.radial_segments=*segments;
            if (*kind=="profile") {
                preset.kind=Scene3DMeshKind::profile;
                const auto value=entry.find("profile");const auto profile=value ? value->get().get<Value::Array>() : std::unexpected(ii::json::ValueError{});
                if (!profile || profile->get().size()<2 || profile->get().size()>maximum_profile_points)
                    return std::unexpected("Invalid preset profile");
                for (const auto& point:profile->get()) {
                    const auto p=triple(point);if (!p || (*p)[0]<0) return std::unexpected("Invalid preset profile point");
                    preset.profile.push_back({(*p)[0],(*p)[1],(*p)[2]});
                }
                for (std::size_t i=1;i<preset.profile.size();++i) {
                    const auto a=preset.profile[i-1],b=preset.profile[i];
                    if ((a.radius==b.radius && a.height==b.height) || (a.radius==0 && b.radius==0))
                        return std::unexpected("Degenerate preset profile segment");
                }
            } else if (*kind=="sphere" || *kind=="panorama" || *kind=="torus") {
                preset.kind=*kind=="sphere" ? Scene3DMeshKind::sphere :
                    *kind=="panorama" ? Scene3DMeshKind::panorama : Scene3DMeshKind::torus;
                const auto radius=real(entry,"radius");const auto subdivisions=integer(entry,"profile_segments");
                if (!radius || *radius<=0 || !subdivisions || *subdivisions<3 || *subdivisions>4096)
                    return std::unexpected("Invalid curved mesh preset");
                preset.radius=*radius;preset.profile_segments=*subdivisions;
                if (preset.kind==Scene3DMeshKind::panorama) {
                    const auto field=entry.find("look_direction");
                    const auto direction=field ? triple(field->get()) : std::nullopt;
                    const auto length=direction ? std::hypot((*direction)[0],(*direction)[1],(*direction)[2]) : 0.;
                    if (!direction || !std::isfinite(length) || length<=0)
                        return std::unexpected("Invalid panorama camera direction");
                    preset.panorama_direction=*direction;
                }
                if (preset.kind==Scene3DMeshKind::torus) {
                    const auto tube=real(entry,"tube_radius");
                    if (!tube || *tube<=0 || *tube>=*radius) return std::unexpected("Invalid torus tube radius");
                    preset.tube_radius=*tube;
                }
            } else return std::unexpected("Unknown mesh preset kind");
        }
        result.push_back(std::move(preset));
    }
    return result;
} catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to load mesh presets");}
  catch (const std::exception& error) {return std::unexpected(error.what());}

std::expected<ii::visual::geometry::Mesh,std::string> generate_scene_3d_mesh(
    const Scene3DMeshPreset& preset,const ii::visual::geometry::Limits& limits,
    const ii::visual::image::ImageView* image,ii::visual::image::Limits image_limits) try {
    using namespace ii::visual::geometry;
    Result<Mesh> generated=std::unexpected(ii::visual::image::Error{ii::visual::image::ErrorCode::invalid_input,"Invalid mesh preset"});
    if (preset.kind==Scene3DMeshKind::depth) {
        if (!image) return std::unexpected("Depth mesh generation requires source pixels");
        generated=depth_mapped_mesh(*image,preset.depth,image_limits,limits);
    } else if (preset.kind==Scene3DMeshKind::box) generated=textured_box(preset.half_size,preset.cross_layout,limits);
    else {
        auto profile=preset.profile;
        if (preset.kind==Scene3DMeshKind::sphere || preset.kind==Scene3DMeshKind::panorama ||
            preset.kind==Scene3DMeshKind::torus) {
            if (preset.profile_segments<3 || preset.profile_segments>4096 || !std::isfinite(preset.radius) || preset.radius<=0 ||
                (preset.kind==Scene3DMeshKind::torus && (!std::isfinite(preset.tube_radius) || preset.tube_radius<=0 || preset.tube_radius>=preset.radius)))
                return std::unexpected("Invalid curved mesh preset");
            profile.clear();profile.reserve(std::size_t(preset.profile_segments)+1);
            for (std::uint32_t i=0;i<=preset.profile_segments;++i) {
                const auto u=double(i)/preset.profile_segments;
                if (preset.kind==Scene3DMeshKind::sphere || preset.kind==Scene3DMeshKind::panorama) {
                    const auto angle=std::numbers::pi*(u-.5);
                    profile.push_back({(i==0 || i==preset.profile_segments) ? 0. : preset.radius*std::cos(angle),
                                       preset.radius*std::sin(angle),1-u});
                } else if (i==preset.profile_segments) profile.push_back({profile.front().radius,profile.front().height,1});
                else {
                    const auto angle=2*std::numbers::pi*u;
                    profile.push_back({preset.radius+preset.tube_radius*std::cos(angle),preset.tube_radius*std::sin(angle),u});
                }
            }
        }
        generated=surface_of_revolution(profile,preset.radial_segments,limits);
    }
    if (!generated) return std::unexpected(generated.error().message);
    if (preset.kind==Scene3DMeshKind::panorama) {
        // The equirectangular texture is viewed from inside: reverse both the
        // face winding and the smooth normals without changing UV orientation.
        for (auto& normal:generated->normals) for (auto& coordinate:normal) coordinate=-coordinate;
        for (std::size_t i=0;i+2<generated->indices.size();i+=3)
            std::swap(generated->indices[i+1],generated->indices[i+2]);
    }
    generated->name=preset.title;return std::move(*generated);
} catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to generate the mesh preset");}
  catch (const std::exception& error) {return std::unexpected(error.what());}
}

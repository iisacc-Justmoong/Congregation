#include "Scene3DPolicy.h"
#include <iiJson>
#include <iiSharedCanvas>
#include <cmath>
#include <limits>
#include <new>
#include <optional>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
std::optional<std::uint64_t> whole(const Value& value) {
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::int64_t>(&value.storage());p && *p>=0) return std::uint64_t(*p);
    return {};
}
std::optional<double> number(const Value& value) {
    if (const auto* p=std::get_if<double>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return double(*p);
    if (const auto* p=std::get_if<std::int64_t>(&value.storage())) return double(*p);
    return {};
}
template<std::size_t N> std::optional<std::array<double,N>> array(const Value& value) {
    const auto entries=value.get<Value::Array>();
    if (!entries || entries->get().size()!=N) return {};
    std::array<double,N> result{};
    for (std::size_t i=0;i<N;++i) {
        const auto value=number(entries->get()[i]);
        if (!value || !std::isfinite(*value)) return {};
        result[i]=*value;
    }
    return result;
}
}

std::expected<Scene3DPolicy,std::string_view> parse_scene_3d_policy(std::string_view bytes) {
    constexpr std::size_t maximum_input=64*1024;
    if (bytes.empty() || bytes.size()>maximum_input) return std::unexpected("Invalid 3D policy size");
    try {
        auto root=ii::json::parse(bytes,{.input_bytes=maximum_input,.output_bytes=maximum_input});
        if (!root) return std::unexpected("Invalid 3D policy JSON");
        const auto object=root->get<Value::Object>();
        if (!object || (object->get().size()!=34 && object->get().size()!=38 && object->get().size()!=44 &&
                        object->get().size()!=49 && object->get().size()!=50 && object->get().size()!=54 &&
                        object->get().size()!=56))
            return std::unexpected("Unsupported 3D policy schema");
        // Existing policy resources keep their original 3D functionality.
        // Work-path tracing requires all four explicit limits in the new form.
        const bool path_policy=object->get().size()>=38;
        const bool paint_policy=object->get().size()>=44;
        const bool deposit_policy=object->get().size()>=49;
        const bool surface_policy=object->get().size()>=50;
        const bool extrusion_policy=object->get().size()>=54;
        const bool solid_policy=object->get().size()==56;
        const auto integer=[&](std::string_view name)->std::optional<std::uint64_t> {
            const auto field=root->find(name);return field ? whole(field->get()) : std::nullopt;
        };
        const auto real=[&](std::string_view name)->std::optional<double> {
            const auto field=root->find(name);const auto value=field ? number(field->get()) : std::nullopt;
            return value && std::isfinite(*value) ? value : std::nullopt;
        };
        const auto vector3=[&](std::string_view name)->std::optional<std::array<double,3>> {
            const auto field=root->find(name);return field ? array<3>(field->get()) : std::nullopt;
        };
        const auto vector4=[&](std::string_view name)->std::optional<std::array<double,4>> {
            const auto field=root->find(name);return field ? array<4>(field->get()) : std::nullopt;
        };
        Scene3DPolicy result;auto& geometry=result.limits.geometry;
        const auto size=[&](std::string_view name,std::size_t& output) {
            const auto value=integer(name);
            if (!value || !*value || *value>std::numeric_limits<std::size_t>::max()) return false;
            output=std::size_t(*value);return true;
        };
        const auto graph=integer("maximum_graph_work"),edge=integer("maximum_preview_edge"),samples=integer("samples"),
            work=integer("maximum_render_work"),alpha=integer("path_minimum_alpha");
        if (integer("version")!=1 || !size("maximum_input_bytes",geometry.input_bytes) ||
            !size("maximum_output_bytes",geometry.output_bytes) || !size("maximum_vertices",geometry.vertices) ||
            !size("maximum_indices",geometry.indices) || !size("maximum_meshes",geometry.meshes) ||
            !size("maximum_nodes",geometry.nodes) || !size("maximum_materials",geometry.materials) ||
            !size("maximum_texture_bytes",geometry.texture_bytes) || !size("maximum_texture_pixels",result.limits.maximum_texture_pixels) ||
            !size("maximum_files",geometry.files) || !size("maximum_depth",geometry.depth) ||
            !size("maximum_archive_bytes",result.maximum_archive_bytes) || !size("maximum_lights",result.maximum_lights) ||
            (path_policy && (!size("maximum_path_pixels",result.maximum_path_pixels) ||
                !size("maximum_path_edges",result.maximum_path_edges) || !size("maximum_path_commands",result.maximum_path_commands) ||
                !alpha || !*alpha || *alpha>255)) ||
            !size("maximum_packing_comparisons",result.maximum_packing_comparisons) || !graph || !*graph ||
            !edge || !*edge || *edge>4096 || !samples || (*samples!=1 && *samples!=4) || !work || !*work ||
            geometry.nodes>*graph/geometry.nodes || result.maximum_lights>1024 ||
            result.maximum_archive_bytes>iiSharedCanvas::SerializationLimits{}.maximumScene3DBytes ||
            result.maximum_archive_bytes<geometry.input_bytes || geometry.output_bytes>geometry.input_bytes)
            return std::unexpected("Invalid 3D policy work limits");
        result.limits.maximum_nodes=geometry.nodes;result.limits.maximum_graph_work=*graph;
        // Older policies reuse explicitly supplied graph/output budgets. The
        // new resource independently budgets geometric intersection work.
        result.limits.maximum_solid_face_pairs=*graph;
        result.limits.maximum_solid_working_bytes=geometry.output_bytes;
        if (solid_policy) {
            const auto pairs=integer("maximum_solid_face_pairs");
            if (!pairs || !*pairs || *pairs>2000000000ULL ||
                !size("maximum_solid_working_bytes",result.limits.maximum_solid_working_bytes) ||
                result.limits.maximum_solid_working_bytes>1024ULL*1024*1024)
                return std::unexpected("Invalid solid Boolean limits");
            result.limits.maximum_solid_face_pairs=*pairs;
        }
        result.maximum_preview_edge=std::uint32_t(*edge);result.samples=std::uint32_t(*samples);result.maximum_render_work=*work;
        if (path_policy) result.path_minimum_alpha=std::uint8_t(*alpha);
        if (paint_policy) {
            const auto minimum=real("paint_minimum_angle"),maximum=real("paint_maximum_angle"),
                minimum_density=real("paint_minimum_texels_per_pixel"),maximum_density=real("paint_maximum_texels_per_pixel");
            const auto width=integer("paint_default_texture_width"),height=integer("paint_default_texture_height");
            if (!minimum || !maximum || *minimum<0 || *maximum>90 || *minimum>*maximum ||
                !minimum_density || !maximum_density || *minimum_density<=0 || *maximum_density<*minimum_density ||
                !width || !height || !*width || !*height || *width>std::numeric_limits<std::uint32_t>::max() ||
                *height>std::numeric_limits<std::uint32_t>::max()) return std::unexpected("Invalid paintability policy");
            result.paintability={*minimum,*maximum,*minimum_density,*maximum_density,std::uint32_t(*width),std::uint32_t(*height)};
        }
        if (deposit_policy) {
            const auto maps=root->find("paint_initial_map_rgba");
            const auto rows=maps ? maps->get().get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            const auto paint_work=integer("maximum_paint_work");
            if (!rows || rows->get().size()!=result.initial_paint_map_rgba.size() ||
                !size("maximum_paint_samples",result.maximum_paint_samples) ||
                !size("maximum_paint_touched_pixels",result.maximum_paint_touched_pixels) ||
                !size("maximum_paint_bytes",result.maximum_paint_bytes) ||
                !paint_work || !*paint_work || result.maximum_paint_samples>*work ||
                std::uint64_t(result.paintability.default_texture_width)*result.paintability.default_texture_height>
                    result.limits.maximum_texture_pixels)
                return std::unexpected("Invalid texture paint limits");
            result.maximum_paint_work=*paint_work;
            for(std::size_t i=0;i<rows->get().size();++i) {
                const auto values=rows->get()[i].get<Value::Array>();
                if(!values || values->get().size()!=4)return std::unexpected("Invalid initial texture paint color");
                for(std::size_t k=0;k<4;++k) {
                    const auto channel=whole(values->get()[k]);
                    if(!channel || *channel>255)return std::unexpected("Invalid initial texture paint color");
                    result.initial_paint_map_rgba[i][k]=std::uint8_t(*channel);
                }
            }
        }
        if(surface_policy) {
            const auto field=root->find("paint_surface_maps");
            const auto values=field ? array<6>(field->get()) : std::nullopt;
            if(!values || (*values)[0]<0 || (*values)[1]<0 || (*values)[2]<0 || (*values)[2]>1 ||
               (*values)[3]<1 || (*values)[4]<(*values)[3] || (*values)[4]>1000000 ||
               (*values)[5]<0 || (*values)[5]>1)
                return std::unexpected("Invalid 3D surface-map policy");
            result.surface_maps={(*values)[0],(*values)[1],(*values)[2],(*values)[3],(*values)[4],(*values)[5]};
        }
        if(extrusion_policy) {
            const auto depth=real("extrusion_depth_metres");
            const auto minimum=integer("extrusion_minimum_alpha");
            const auto side=vector4("extrusion_side_color");
            if(!depth || *depth<=0 || !minimum || !*minimum || *minimum>255 || !side ||
               !size("maximum_extrusion_work",result.maximum_extrusion_work))
                return std::unexpected("Invalid solid extrusion policy");
            for(std::size_t i=0;i<side->size();++i) {
                if((*side)[i]<0 || (*side)[i]>1)return std::unexpected("Invalid extrusion material color");
                result.extrusion_side_color[i]=static_cast<float>((*side)[i]);
            }
            result.extrusion_depth_metres=*depth;result.extrusion_minimum_alpha=std::uint8_t(*minimum);
        }
        const auto units=real("metres_per_unit"),fov=real("camera_fov"),margin=real("camera_margin"),
            radius=real("minimum_radius"),near=real("near_fraction"),far=real("far_margin"),ambient=real("ambient"),
            intensity=real("light_intensity"),height=real("ground_height"),clearance=real("ground_clearance");
        const auto direction=vector3("camera_direction"),up=vector3("camera_up"),light=vector3("light_direction");
        const auto background=vector4("background"),plate=vector4("ground_plate");
        if (!units || *units<=0 || !direction || !up || !fov || *fov<=0 || *fov>=179 || !margin || *margin<=1 ||
            !radius || *radius<=0 || !near || *near<=0 || *near>=1 || !far || *far<=1 || !ambient || *ambient<0 ||
            !background || !light || !intensity || *intensity<0 || !plate || (*plate)[0]>=(*plate)[1] ||
            (*plate)[2]>=(*plate)[3] || !height || !clearance || *clearance<0)
            return std::unexpected("Invalid 3D policy camera, light or ground values");
        for (double component:*background) if (component<0 || component>1) return std::unexpected("Invalid 3D background color");
        const ii::render3d::Vec3 dir{(*direction)[0],(*direction)[1],(*direction)[2]},u{(*up)[0],(*up)[1],(*up)[2]},
            lamp{(*light)[0],(*light)[1],(*light)[2]};
        const auto cross=ii::render3d::Vec3{dir.y*u.z-dir.z*u.y,dir.z*u.x-dir.x*u.z,dir.x*u.y-dir.y*u.x};
        if (!std::isfinite(std::hypot(cross.x,cross.y,cross.z)) || std::hypot(cross.x,cross.y,cross.z)<=0 ||
            !std::isfinite(std::hypot(lamp.x,lamp.y,lamp.z)) || std::hypot(lamp.x,lamp.y,lamp.z)<=0)
            return std::unexpected("Invalid 3D policy direction");
        result.import.metres_per_unit=*units;
        result.framing={dir,u,*fov,*margin,*radius,*near,*far,0,0};
        result.default_view.ambient=*ambient;result.default_view.background={(*background)[0],(*background)[1],(*background)[2],(*background)[3]};
        result.default_view.lights.push_back({lamp,*intensity});
        result.plate={(*plate)[0],(*plate)[1],(*plate)[2],(*plate)[3]};result.ground_height=*height;result.clearance=*clearance;
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to parse 3D policy");}
      catch (...) {return std::unexpected("Cannot parse 3D policy");}
}
} // namespace congregation::native

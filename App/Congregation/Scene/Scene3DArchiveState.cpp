#include "Scene3DArchiveState.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <set>
#include <stdexcept>

namespace congregation::native {
namespace {
using ii::visual::geometry::Scene;
struct Writer final {
    std::vector<std::uint8_t> bytes;std::size_t maximum;
    void room(std::size_t n) {if (bytes.size()>maximum || n>maximum-bytes.size()) throw std::length_error("3D archive exceeds its byte budget");}
    void byte(std::uint8_t v) {room(1);bytes.push_back(v);}
    void u32(std::uint32_t v) {room(4);for(int i=0;i<4;++i) bytes.push_back(std::uint8_t(v>>(i*8)));}
    void u64(std::uint64_t v) {room(8);for(int i=0;i<8;++i) bytes.push_back(std::uint8_t(v>>(i*8)));}
    void count(std::size_t n) {if(n>std::numeric_limits<std::uint32_t>::max()) throw std::length_error("3D archive count is too large");u32(static_cast<std::uint32_t>(n));}
    void real(double v) {if(!std::isfinite(v)) throw std::invalid_argument("Nonfinite 3D archive value");u64(std::bit_cast<std::uint64_t>(v));}
    void text(std::string_view s) {count(s.size());room(s.size());bytes.insert(bytes.end(),s.begin(),s.end());}
    void data(std::span<const std::uint8_t> v) {count(v.size());room(v.size());bytes.insert(bytes.end(),v.begin(),v.end());}
};
struct Reader final {
    std::span<const std::uint8_t> bytes;
    std::uint8_t byte() {if(bytes.empty()) throw std::invalid_argument("Truncated 3D archive");const auto v=bytes.front();bytes=bytes.subspan(1);return v;}
    std::uint32_t u32() {std::uint32_t v=0;for(int i=0;i<4;++i)v|=std::uint32_t(byte())<<(i*8);return v;}
    std::uint64_t u64() {std::uint64_t v=0;for(int i=0;i<8;++i)v|=std::uint64_t(byte())<<(i*8);return v;}
    double real() {const auto v=std::bit_cast<double>(u64());if(!std::isfinite(v))throw std::invalid_argument("Nonfinite 3D archive value");return v;}
    std::size_t count(std::size_t maximum,std::size_t minimum_bytes=1) {
        const auto n=std::size_t(u32());
        if (n>maximum || (minimum_bytes && n>bytes.size()/minimum_bytes)) throw std::length_error("3D archive exceeds its count budget");
        return n;
    }
    std::string text() {const auto n=count(bytes.size());std::string v(reinterpret_cast<const char*>(bytes.data()),n);bytes=bytes.subspan(n);return v;}
    std::vector<std::uint8_t> data(std::size_t maximum) {
        const auto n=count(maximum);std::vector<std::uint8_t> v(bytes.begin(),bytes.begin()+std::ptrdiff_t(n));bytes=bytes.subspan(n);return v;
    }
};
template<class Container> void write_vectors(Writer& out,const Container& values) {
    out.count(values.size());for (const auto& value:values) for (const auto component:value) out.real(component);
}
template<class Container> void read_vectors(Reader& in,Container& values,std::size_t maximum,std::size_t components) {
    const auto n=in.count(maximum,components*sizeof(double));values.resize(n);
    for (auto& value:values) for (auto& component:value) component=in.real();
}
void write_indices(Writer& out,const std::vector<std::uint32_t>& values) {
    out.count(values.size());for(auto value:values)out.u32(value);
}
void read_indices(Reader& in,std::vector<std::uint32_t>& values,std::size_t maximum) {
    const auto n=in.count(maximum,4);values.reserve(n);for(std::size_t i=0;i<n;++i)values.push_back(in.u32());
}
void write_optional_index(Writer& out,const std::optional<std::size_t>& value) {
    out.byte(value.has_value());if(value)out.u64(*value);
}
std::optional<std::size_t> read_optional_index(Reader& in) {
    const auto present=in.byte();if(present>1)throw std::invalid_argument("Invalid 3D optional value");
    if(!present)return {};const auto n=in.u64();if(n>std::numeric_limits<std::size_t>::max())throw std::length_error("3D index is too large");return std::size_t(n);
}
}

std::expected<std::vector<std::uint8_t>,std::string> encode_scene_archive_state(
    const Scene3DState& state,const Scene3DWorkLimits& limits,std::size_t maximum_bytes) {
    try {
        if (!maximum_bytes || !limits.maximum_nodes || state.graph.paint_targets.size()>limits.maximum_graph_work)
            return std::unexpected("Invalid 3D archive work budget");
        auto projected=project_scene_3d(state,limits);if(!projected)return std::unexpected(projected.error());
        const auto& scene=*projected;Writer out{{},maximum_bytes};
        out.real(scene.metres_per_unit);out.byte(scene.up_axis==ii::visual::geometry::UpAxis::y ? 0 : 1);
        out.count(scene.meshes.size());
        for(const auto& mesh:scene.meshes) {
            out.text(mesh.name);write_vectors(out,mesh.positions);write_vectors(out,mesh.normals);write_vectors(out,mesh.texcoords);
            write_indices(out,mesh.indices);write_optional_index(out,mesh.material);write_indices(out,mesh.source_faces);
            out.count(mesh.face_materials.size());for(const auto material:mesh.face_materials)write_optional_index(out,material);
            out.data(mesh.face_attributes);
        }
        out.count(scene.materials.size());
        for(const auto& material:scene.materials) {
            out.text(material.name);for(auto value:material.base_color)out.real(value);
            out.real(material.metallic);out.real(material.roughness);write_optional_index(out,material.base_color_texture);
            out.byte(material.double_sided);out.text(material.alpha_mode);out.real(material.alpha_cutoff);
            for(const auto texture:material.auxiliary_textures)write_optional_index(out,texture);
        }
        out.count(scene.textures.size());for(const auto& texture:scene.textures) {
            out.text(texture.name);out.text(texture.format_hint);out.data(texture.bytes);
        }
        out.u64(state.graph.revision);out.count(state.graph.objects.size());
        std::set<ii::scene3d::Id> ids;
        for(const auto& object:state.graph.objects) {
            ids.insert(object.id);out.u64(object.id);out.u64(object.parent);out.byte(object.kind==ii::scene3d::Kind::object ? 0 : 1);
            for(auto value:object.local.matrix)out.real(value);
            out.text(object.geometry);out.byte(object.bounds.has_value());
            if(object.bounds) {for(auto value:object.bounds->minimum)out.real(value);for(auto value:object.bounds->maximum)out.real(value);}
        }
        if(state.labels.size()>limits.maximum_nodes) return std::unexpected("3D labels exceed their work budget");
        out.count(state.labels.size());for(const auto& [id,label]:state.labels) {
            if(!ids.contains(id))return std::unexpected("A 3D label refers to a missing object");out.u64(id);out.text(label);
        }
        out.count(state.graph.paint_targets.size());for(const auto& target:state.graph.paint_targets) {
            out.u64(target.object);out.text(target.geometry);out.text(target.surface);out.u32(target.material_slot);out.u32(target.uv_set);
        }
        return std::move(out.bytes);
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to encode the 3D archive");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DState,std::string> decode_scene_archive_state(
    std::span<const std::uint8_t> bytes,const Scene3DWorkLimits& limits,std::size_t maximum_bytes,unsigned version) {
    try {
        if(!maximum_bytes || bytes.empty() || bytes.size()>maximum_bytes || !limits.maximum_nodes || (version!=2 && version!=3))
            return std::unexpected("Invalid 3D archive size or budget");
        Reader in{bytes};auto source=std::make_shared<Scene>();
        source->metres_per_unit=in.real();const auto axis=in.byte();if(axis>1)throw std::invalid_argument("Invalid 3D up axis");
        source->up_axis=axis ? ii::visual::geometry::UpAxis::z : ii::visual::geometry::UpAxis::y;
        const auto meshes=in.count(limits.geometry.meshes,4);source->meshes.reserve(meshes);
        std::size_t total_vertices=0,total_indices=0;
        for(std::size_t i=0;i<meshes;++i) {
            ii::visual::geometry::Mesh mesh;mesh.name=in.text();
            read_vectors(in,mesh.positions,limits.geometry.vertices-total_vertices,3);total_vertices+=mesh.positions.size();
            read_vectors(in,mesh.normals,mesh.positions.size(),3);read_vectors(in,mesh.texcoords,mesh.positions.size(),2);
            read_indices(in,mesh.indices,limits.geometry.indices-total_indices);total_indices+=mesh.indices.size();
            mesh.material=read_optional_index(in);read_indices(in,mesh.source_faces,mesh.indices.size()/3);
            const auto face_materials=in.count(mesh.indices.size()/3);mesh.face_materials.reserve(face_materials);
            for(std::size_t face=0;face<face_materials;++face)mesh.face_materials.push_back(read_optional_index(in));
            mesh.face_attributes=in.data(mesh.indices.size()/3);
            source->meshes.push_back(std::move(mesh));
        }
        const auto materials=in.count(limits.geometry.materials,4);source->materials.reserve(materials);
        for(std::size_t i=0;i<materials;++i) {
            ii::visual::geometry::Material material;material.name=in.text();
            for(auto& value:material.base_color)value=static_cast<float>(in.real());
            material.metallic=static_cast<float>(in.real());material.roughness=static_cast<float>(in.real());
            material.base_color_texture=read_optional_index(in);const auto sided=in.byte();if(sided>1)throw std::invalid_argument("Invalid 3D sidedness");
            material.double_sided=sided;material.alpha_mode=in.text();material.alpha_cutoff=static_cast<float>(in.real());
            if(version>=3)for(auto& texture:material.auxiliary_textures)texture=read_optional_index(in);
            source->materials.push_back(std::move(material));
        }
        const auto textures=in.count(limits.geometry.files,4);source->textures.reserve(textures);std::size_t texture_bytes=0;
        for(std::size_t i=0;i<textures;++i) {
            ii::visual::geometry::Texture texture;texture.name=in.text();texture.format_hint=in.text();
            texture.bytes=in.data(limits.geometry.texture_bytes-texture_bytes);texture_bytes+=texture.bytes.size();
            source->textures.push_back(std::move(texture));
        }
        Scene3DState result;result.graph.revision=in.u64();
        const auto nodes=in.count(limits.maximum_nodes,8+8+1+16*8+4+1);result.graph.objects.reserve(nodes);
        for(std::size_t i=0;i<nodes;++i) {
            ii::scene3d::Object object;object.id=in.u64();object.parent=in.u64();const auto kind=in.byte();
            if(kind>1)throw std::invalid_argument("Invalid 3D object kind");object.kind=kind ? ii::scene3d::Kind::group : ii::scene3d::Kind::object;
            for(auto& value:object.local.matrix)value=in.real();object.geometry=in.text();
            const auto bounded=in.byte();if(bounded>1)throw std::invalid_argument("Invalid 3D bounds flag");
            if(bounded) {ii::scene3d::Bounds b;for(auto& value:b.minimum)value=in.real();for(auto& value:b.maximum)value=in.real();object.bounds=b;}
            result.graph.objects.push_back(std::move(object));
        }
        const auto labels=in.count(limits.maximum_nodes,12);
        for(std::size_t i=0;i<labels;++i) {const auto id=in.u64();auto label=in.text();if(!result.labels.emplace(id,std::move(label)).second)throw std::invalid_argument("Duplicate 3D label");}
        const auto target_limit=std::min<std::uint64_t>(limits.maximum_graph_work,std::numeric_limits<std::size_t>::max());
        const auto targets=in.count(static_cast<std::size_t>(target_limit),24);result.graph.paint_targets.reserve(targets);
        for(std::size_t i=0;i<targets;++i) {
            ii::scene3d::SurfaceTarget target;target.object=in.u64();target.geometry=in.text();target.surface=in.text();
            target.material_slot=in.u32();target.uv_set=in.u32();result.graph.paint_targets.push_back(std::move(target));
        }
        if(!in.bytes.empty())return std::unexpected("Trailing bytes in the 3D archive");
        result.source=std::move(source);
        auto projected=project_scene_3d(result,limits);if(!projected)return std::unexpected(projected.error());
        std::set<ii::scene3d::Id> ids;for(const auto& object:result.graph.objects)ids.insert(object.id);
        for(const auto& [id,label]:result.labels) { (void)label;if(!ids.contains(id))return std::unexpected("A 3D label refers to a missing object"); }
        result.source=std::make_shared<const Scene>(std::move(*projected));return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to decode the 3D archive");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

#include "Scene3DBridge.h"
#include "Scene3DPrintability.h"
#include <iiVisualCodec/SolidBoolean.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <deque>
#include <limits>
#include <new>
#include <numbers>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace congregation::native {
namespace {
using ii::scene3d::Id;
using ii::visual::geometry::Scene;

// Bound the scene SDK's validation before asking it to traverse ancestors.
std::expected<void,std::string> graph_budget(std::size_t count,const Scene3DWorkLimits& limits) {
    if (!count || !limits.maximum_nodes || !limits.maximum_graph_work || count>limits.maximum_nodes ||
        count>limits.maximum_graph_work/count)
        return std::unexpected("3D scene exceeds the hierarchy work budget");
    return {};
}
std::optional<std::size_t> mesh_index(std::string_view id,std::size_t count) {
    constexpr std::string_view prefix="mesh:";
    if (!id.starts_with(prefix)) return {};
    id.remove_prefix(prefix.size());std::size_t value=0;
    const auto parsed=std::from_chars(id.data(),id.data()+id.size(),value);
    if (id.empty() || parsed.ec!=std::errc{} || parsed.ptr!=id.data()+id.size() || value>=count) return {};
    return value;
}
std::optional<ii::scene3d::Bounds> mesh_bounds(const ii::visual::geometry::Mesh& mesh) {
    if (mesh.positions.empty()) return {};
    ii::scene3d::Bounds bounds{mesh.positions.front(),mesh.positions.front()};
    for (const auto& point:mesh.positions) for (std::size_t axis=0;axis<3;++axis) {
        bounds.minimum[axis]=std::min(bounds.minimum[axis],point[axis]);
        bounds.maximum[axis]=std::max(bounds.maximum[axis],point[axis]);
    }
    return bounds;
}
std::uint8_t srgb(std::uint8_t linear) {
    const auto value=double(linear)/255.;
    const auto encoded=value<=.0031308 ? 12.92*value : 1.055*std::pow(value,1./2.4)-.055;
    return std::uint8_t(std::lround(std::clamp(encoded,0.,1.)*255.));
}
double linear(std::uint8_t encoded) {
    const double value=double(encoded)/255.;
    return value<=.04045 ? value/12.92 : std::pow((value+.055)/1.055,2.4);
}
} // namespace

std::expected<Scene3DState,std::string> import_scene_3d(
    std::span<const std::uint8_t> bytes,std::string_view extension,
    const ii::visual::asset3d::ImportOptions& options,const Scene3DWorkLimits& limits) {
    try {
        auto decoded=ii::visual::asset3d::decode(bytes,extension,options,limits.geometry);
        if (!decoded) return std::unexpected(decoded.error().message);
        // Scene commands use metres and +Y up. Move the codec's basis into
        // each root transform once so ground/packing and rendering share the
        // same world units while all mesh instances and hierarchy stay intact.
        const auto units=decoded->metres_per_unit;
        ii::visual::geometry::Transform basis;
        basis.matrix={units,0,0,0, 0,units,0,0, 0,0,units,0, 0,0,0,1};
        if (decoded->up_axis==ii::visual::geometry::UpAxis::z)
            basis.matrix={units,0,0,0, 0,0,units,0, 0,-units,0,0, 0,0,0,1};
        for (auto& node:decoded->nodes) if (!node.parent) {
            auto transform=ii::visual::geometry::compose(basis,node.transform);
            if (!transform) return std::unexpected(transform.error().message);
            node.transform=*transform;
        }
        decoded->metres_per_unit=1;decoded->up_axis=ii::visual::geometry::UpAxis::y;
        std::size_t nodes=decoded->nodes.size();
        if (nodes>limits.maximum_nodes) return std::unexpected("3D scene exceeds its node budget");
        for (const auto& node:decoded->nodes) if (node.meshes.size()>1) {
            if (node.meshes.size()>limits.maximum_nodes-nodes) return std::unexpected("3D scene exceeds its node budget");
            nodes+=node.meshes.size();
        }
        if (auto budget=graph_budget(nodes,limits);!budget) return std::unexpected(budget.error());
        Scene3DState result;result.graph.objects.reserve(nodes);
        Id next=static_cast<Id>(decoded->nodes.size())+1;
        for (std::size_t index=0;index<decoded->nodes.size();++index) {
            const auto& input=decoded->nodes[index];const Id id=static_cast<Id>(index)+1;
            ii::scene3d::Object node;node.id=id;node.parent=input.parent ? static_cast<Id>(*input.parent)+1 : 0;
            node.local.matrix=input.transform.matrix;
            node.kind=input.meshes.size()==1 ? ii::scene3d::Kind::object : ii::scene3d::Kind::group;
            if (input.meshes.size()==1) {
                const auto mesh=input.meshes.front();node.geometry="mesh:"+std::to_string(mesh);
                node.bounds=mesh_bounds(decoded->meshes[mesh]);
                if (!node.bounds) return std::unexpected("3D mesh has no bounded geometry");
            }
            result.labels.emplace(id,input.name);result.graph.objects.push_back(std::move(node));
            if (input.meshes.size()>1) for (const auto mesh:input.meshes) {
                ii::scene3d::Object child;child.id=next++;child.parent=id;child.geometry="mesh:"+std::to_string(mesh);
                child.bounds=mesh_bounds(decoded->meshes[mesh]);
                if (!child.bounds) return std::unexpected("3D mesh has no bounded geometry");
                result.labels.emplace(child.id,decoded->meshes[mesh].name);result.graph.objects.push_back(std::move(child));
            }
        }
        result.source=std::make_shared<const Scene>(std::move(*decoded));
        auto projected=project_scene_3d(result,limits);
        if (!projected) return std::unexpected(projected.error());
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to import the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene,std::string> project_scene_3d(const Scene3DState& state,const Scene3DWorkLimits& limits,
                                                std::vector<ii::scene3d::Id>* node_ids) {
    try {
        if (!state.source) return std::unexpected("The 3D geometry source is unavailable");
        if (auto budget=graph_budget(state.graph.objects.size(),limits);!budget) return std::unexpected(budget.error());
        auto checked=ii::scene3d::world_transform(state.graph,state.graph.objects.front().id);
        if (!checked) return std::unexpected(checked.error().message);
        std::unordered_map<Id,std::vector<const ii::scene3d::Object*>> children;
        children.reserve(state.graph.objects.size()+1);
        for (const auto& item:state.graph.objects) children[item.parent].push_back(&item);
        std::deque<const ii::scene3d::Object*> pending;
        for (const auto* root:children[0]) pending.push_back(root);
        std::unordered_map<Id,std::size_t> indices;indices.reserve(state.graph.objects.size());
        Scene result=*state.source;result.nodes.clear();result.nodes.reserve(state.graph.objects.size());
        std::vector<Id> ids;if (node_ids) ids.reserve(state.graph.objects.size());
        while (!pending.empty()) {
            const auto* item=pending.front();pending.pop_front();
            ii::visual::geometry::Node node;
            if (const auto label=state.labels.find(item->id);label!=state.labels.end()) node.name=label->second;
            if (item->parent) {
                const auto parent=indices.find(item->parent);
                if (parent==indices.end()) return std::unexpected("3D scene parent order is invalid");
                node.parent=parent->second;
            }
            node.transform.matrix=item->local.matrix;
            if (!item->geometry.empty()) {
                const auto mesh=mesh_index(item->geometry,result.meshes.size());
                if (!mesh) return std::unexpected("3D object refers to missing geometry");
                node.meshes.push_back(*mesh);
            }
            indices.emplace(item->id,result.nodes.size());result.nodes.push_back(std::move(node));
            if (node_ids) ids.push_back(item->id);
            if (const auto found=children.find(item->id);found!=children.end())
                for (const auto* child:found->second) pending.push_back(child);
        }
        if (result.nodes.size()!=state.graph.objects.size()) return std::unexpected("3D scene hierarchy is disconnected");
        if (auto valid=ii::visual::geometry::validate(result,limits.geometry);!valid) return std::unexpected(valid.error().message);
        if (node_ids) *node_ids=std::move(ids);
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to project the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DState,std::string> edit_scene_3d(const Scene3DState& state,const ii::scene3d::Command& command,
                                                    const Scene3DWorkLimits& limits,std::string_view group_label) {
    try {
        if (auto budget=graph_budget(state.graph.objects.size(),limits);!budget) return std::unexpected(budget.error());
        auto edited=ii::scene3d::apply(state.graph,command);
        if (!edited) return std::unexpected(edited.error().message);
        if (auto budget=graph_budget(edited->scene.objects.size(),limits);!budget) return std::unexpected(budget.error());
        Scene3DState result{state.source,std::move(edited->scene),state.labels};
        for (const auto id:edited->removed) result.labels.erase(id);
        if (const auto* group=std::get_if<ii::scene3d::Group>(&command)) result.labels[group->id]=std::string(group_label);
        auto projected=project_scene_3d(result,limits);
        if (!projected) return std::unexpected(projected.error());
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to edit the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DState,std::string> split_scene_3d(const Scene3DState& state,
    std::span<const ii::scene3d::Id> selection,const Scene3DWorkLimits& limits) {
    try {
        if (!state.source || selection.empty() || selection.size()>limits.maximum_nodes)
            return std::unexpected("Select at least one 3D mesh object");
        if (auto budget=graph_budget(state.graph.objects.size(),limits);!budget) return std::unexpected(budget.error());
        auto initial=project_scene_3d(state,limits);if (!initial) return std::unexpected(initial.error());
        auto source=std::make_shared<Scene>(*state.source);
        Scene3DState result{source,state.graph,state.labels};
        std::set<Id> unique;Id next=0;std::size_t appended=0;bool changed=false;
        for (const auto& object:result.graph.objects) next=std::max(next,object.id);
        for (const auto id:selection) {
            if (!id || !unique.insert(id).second) return std::unexpected("Invalid or duplicate 3D object selection");
            auto object=std::ranges::find(result.graph.objects,id,&ii::scene3d::Object::id);
            if (object==result.graph.objects.end() || object->kind!=ii::scene3d::Kind::object)
                return std::unexpected("Select 3D mesh objects to split");
            const auto index=mesh_index(object->geometry,source->meshes.size());
            if (!index) return std::unexpected("The selected 3D geometry is unavailable");
            auto parts=ii::visual::geometry::split_edge_connected_components(source->meshes[*index],
                std::min(limits.geometry.meshes,limits.maximum_nodes),limits.geometry);
            if (!parts) return std::unexpected(parts.error().message);
            if (parts->size()<2) continue;
            if (parts->size()>limits.maximum_nodes-result.graph.objects.size() ||
                appended>limits.geometry.meshes || parts->size()>limits.geometry.meshes-appended ||
                parts->size()>std::numeric_limits<Id>::max()-next)
                return std::unexpected("Splitting exceeds the 3D object or geometry budget");
            const auto name=result.labels.contains(id) ? result.labels.at(id) : std::string("3D Object");
            std::vector<ii::scene3d::SurfaceTarget> targets;
            for (const auto& target:result.graph.paint_targets) if (target.object==id) targets.push_back(target);
            std::erase_if(result.graph.paint_targets,[&](const auto& target) {return target.object==id;});
            object->kind=ii::scene3d::Kind::group;object->geometry.clear();object->bounds.reset();
            for (std::size_t i=0;i<parts->size();++i) {
                const auto bounds=mesh_bounds((*parts)[i]);if (!bounds) return std::unexpected("A split component has no geometry");
                const auto geometry=std::string("mesh:")+std::to_string(source->meshes.size());
                source->meshes.push_back(std::move((*parts)[i]));++appended;
                const auto child=++next;
                result.graph.objects.push_back(ii::scene3d::Object{child,id,ii::scene3d::Kind::object,{},geometry,*bounds});
                result.labels.emplace(child,name+" "+std::to_string(i+1));
                for (auto target:targets) {target.object=child;target.geometry=geometry;result.graph.paint_targets.push_back(std::move(target));}
            }
            changed=true;
        }
        if (!changed) return std::unexpected("The selected meshes contain no disconnected components");
        if (auto budget=graph_budget(result.graph.objects.size(),limits);!budget) return std::unexpected(budget.error());
        // Discard only geometry no longer referenced by any graph object.
        // Shared original meshes and all materials/textures remain intact.
        std::vector<bool> used(source->meshes.size());
        for (const auto& object:result.graph.objects) if (!object.geometry.empty()) {
            const auto index=mesh_index(object.geometry,source->meshes.size());
            if (!index) return std::unexpected("A 3D object refers to missing geometry");
            used[*index]=true;
        }
        std::vector<std::size_t> remap(source->meshes.size());std::vector<ii::visual::geometry::Mesh> compact;
        for (std::size_t i=0;i<source->meshes.size();++i) if (used[i]) {
            remap[i]=compact.size();compact.push_back(std::move(source->meshes[i]));
        }
        source->meshes=std::move(compact);
        std::unordered_map<Id,std::string> geometry;
        for (auto& object:result.graph.objects) if (!object.geometry.empty()) {
            const auto index=mesh_index(object.geometry,used.size());
            object.geometry="mesh:"+std::to_string(remap[*index]);geometry.emplace(object.id,object.geometry);
        }
        for (auto& target:result.graph.paint_targets) {
            const auto found=geometry.find(target.object);
            if (found==geometry.end()) return std::unexpected("A 3D paint target lost its geometry");
            target.geometry=found->second;
        }
        auto checked=project_scene_3d(result,limits);if (!checked) return std::unexpected(checked.error());
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to split 3D geometry");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<Scene3DState,std::string> unify_scene_3d(const Scene3DState& state,const Scene3DWorkLimits& limits) {
    try {
        auto projected=project_scene_3d(state,limits);if(!projected)return std::unexpected(projected.error());
        const ii::visual::geometry::SolidBooleanLimits booleanLimits{limits.geometry,
            limits.maximum_solid_face_pairs ? limits.maximum_solid_face_pairs : limits.maximum_graph_work,
            limits.maximum_solid_working_bytes ? limits.maximum_solid_working_bytes : limits.geometry.output_bytes};
        auto scene=ii::visual::geometry::SolidSceneUnion{}.execute(*projected,booleanLimits);
        if(!scene)return std::unexpected(scene.error().message);
        if (const auto printable=validate_print_solid_inputs(*scene,limits);!printable)
            return std::unexpected(printable.error());
        if(state.graph.revision==std::numeric_limits<std::uint64_t>::max())
            return std::unexpected("The 3D scene revision is exhausted");
        const auto bounds=mesh_bounds(scene->meshes.front());if(!bounds)return std::unexpected("The unified scene has no geometry");
        Scene3DState result;result.graph.revision=state.graph.revision+1;
        result.graph.objects.push_back(ii::scene3d::Object{1,0,ii::scene3d::Kind::object,{},"mesh:0",*bounds});
        result.labels.emplace(1,"Unified Scene");
        // Identical surface capabilities from multiple source instances refer
        // to the same unified object; preserve each distinct target once.
        std::set<std::tuple<std::string,std::uint32_t,std::uint32_t>> unique;
        for(const auto& target:state.graph.paint_targets)
            if(unique.emplace(target.surface,target.material_slot,target.uv_set).second)
                result.graph.paint_targets.push_back({1,"mesh:0",target.surface,target.material_slot,target.uv_set});
        result.source=std::make_shared<const Scene>(std::move(*scene));
        auto checked=project_scene_3d(result,limits);if(!checked)return std::unexpected(checked.error());
        return result;
    } catch(const std::bad_alloc&) {return std::unexpected("Insufficient memory to unify the 3D scene");}
      catch(const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<std::vector<std::uint8_t>,std::string> encode_scene_3d(const Scene3DState& state,
                                                                    const Scene3DWorkLimits& limits) {
    try {
        auto projected=project_scene_3d(state,limits);
        if (!projected) return std::unexpected(projected.error());
        auto encoded=ii::visual::asset3d::encode(*projected,ii::visual::asset3d::Format::glb,"scene.glb",limits.geometry);
        if (!encoded) return std::unexpected(encoded.error().message);
        if (encoded->files.size()!=1 || encoded->main_file!="scene.glb" || encoded->files.front().name!="scene.glb" ||
            encoded->files.front().bytes.empty()) return std::unexpected("The 3D codec did not produce a self-contained GLB");
        return std::move(encoded->files.front().bytes);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to encode the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<ii::render3d::Camera,std::string> frame_scene_3d(const Scene3DState& state,
                                                               const Scene3DWorkLimits& limits,
                                                               const Scene3DFraming& policy) {
    const auto finite=[](ii::render3d::Vec3 p) {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);};
    if (!policy.width || !policy.height || !finite(policy.direction) || !finite(policy.up) ||
        !std::isfinite(policy.vertical_fov_degrees) || policy.vertical_fov_degrees<=0 || policy.vertical_fov_degrees>=179 ||
        !std::isfinite(policy.margin) || policy.margin<=1 || !std::isfinite(policy.minimum_radius) || policy.minimum_radius<=0 ||
        !std::isfinite(policy.near_fraction) || policy.near_fraction<=0 || policy.near_fraction>=1 ||
        !std::isfinite(policy.far_margin) || policy.far_margin<=1) return std::unexpected("Invalid 3D camera framing policy");
    const double length=std::hypot(policy.direction.x,policy.direction.y,policy.direction.z);
    const auto cross=ii::render3d::Vec3{policy.direction.y*policy.up.z-policy.direction.z*policy.up.y,
        policy.direction.z*policy.up.x-policy.direction.x*policy.up.z,
        policy.direction.x*policy.up.y-policy.direction.y*policy.up.x};
    if (!std::isfinite(length) || length<=0 || !std::isfinite(std::hypot(cross.x,cross.y,cross.z)) ||
        std::hypot(cross.x,cross.y,cross.z)<=0) return std::unexpected("Invalid 3D camera direction");
    auto projected=project_scene_3d(state,limits);if (!projected) return std::unexpected(projected.error());
    const auto bounds=ii::visual::geometry::bounds(*projected,limits.geometry);
    if (!bounds) return std::unexpected(bounds.error().message);
    const auto& a=bounds->minimum;const auto& b=bounds->maximum;
    const ii::render3d::Vec3 center{a[0]+(b[0]-a[0])/2,a[1]+(b[1]-a[1])/2,a[2]+(b[2]-a[2])/2};
    const double radius=std::max(policy.minimum_radius,std::hypot(b[0]-a[0],b[1]-a[1],b[2]-a[2])/2);
    const double vertical=policy.vertical_fov_degrees*std::numbers::pi/360.;
    const double horizontal=std::atan(std::tan(vertical)*double(policy.width)/policy.height);
    const double distance=radius*policy.margin/std::sin(std::min(vertical,horizontal));
    const ii::render3d::Vec3 camera{center.x+policy.direction.x/length*distance,
        center.y+policy.direction.y/length*distance,center.z+policy.direction.z/length*distance};
    const double near_plane=std::max(distance-radius*policy.far_margin,distance*policy.near_fraction);
    const double far_plane=distance+radius*policy.far_margin;
    if (!finite(center) || !finite(camera) || !std::isfinite(radius) || !std::isfinite(distance) ||
        !std::isfinite(near_plane) || !std::isfinite(far_plane) || near_plane<=0 || far_plane<=near_plane)
        return std::unexpected("3D scene bounds exceed the camera numeric range");
    return ii::render3d::Camera{camera,center,policy.up,policy.vertical_fov_degrees,near_plane,far_plane};
}

std::expected<ii::render3d::Snapshot,std::string> scene_3d_render_snapshot(const Scene3DRenderRequest& request) {
    try {
        std::vector<Id> node_ids;
        auto projected=project_scene_3d(request.state,request.limits,&node_ids);
        if (!projected) return std::unexpected(projected.error());
        if (!request.output.width || !request.output.height || !request.output.samples || !request.output.max_work)
            return std::unexpected("Invalid 3D render dimensions or work budget");
        const auto pixels=std::uint64_t(request.output.width)*request.output.height;
        if (pixels>request.output.max_work/request.output.samples) return std::unexpected("3D render exceeds the work budget");
        // The spatial renderer charges the actual traversal per ray; a
        // full-frame triangle product would reject large sparse meshes early.
        const auto maximum_triangles=request.output.max_work;
        std::uint64_t triangle_count=0;
        for (const auto& node:projected->nodes) for (const auto index:node.meshes) {
            const auto count=projected->meshes[index].indices.size()/3;
            if (count>maximum_triangles-triangle_count) return std::unexpected("3D render exceeds the triangle budget");
            triangle_count+=count;
        }
        if (request.lights.size()>maximum_triangles-triangle_count)
            return std::unexpected("3D render exceeds the lighting budget");
        if(triangle_count>std::numeric_limits<std::size_t>::max())
            return std::unexpected("3D render geometry exceeds the addressable range");
        auto meshes=ii::visual::geometry::flatten(*projected,request.limits.geometry);
        if (!meshes) return std::unexpected(meshes.error().message);
        std::vector<Id> mesh_owners;mesh_owners.reserve(meshes->size());
        for (std::size_t i=0;i<projected->nodes.size();++i)
            for (std::size_t k=0;k<projected->nodes[i].meshes.size();++k) mesh_owners.push_back(node_ids[i]);
        if (mesh_owners.size()!=meshes->size()) return std::unexpected("3D mesh instance ownership is inconsistent");
        // Empty target selection retains the default all-surface behavior.
        // Explicit targets use scene material indices (UINT32_MAX denotes the
        // default material), and this codec exposes UV set zero. Unsupported
        // UV sets cannot become paintable by mistake.
        std::unordered_map<Id,std::unordered_set<std::uint32_t>> selected_targets;
        if (request.state.graph.paint_targets.size()>request.limits.maximum_graph_work)
            return std::unexpected("3D paint targets exceed the work budget");
        for (const auto& target:request.state.graph.paint_targets)
            if (target.uv_set==0) selected_targets[target.object].insert(target.material_slot);
        std::unordered_set<Id> allowed_objects;
        if(!request.paint_objects.empty()) {
            if(request.paint_objects.size()>request.limits.maximum_nodes)
                return std::unexpected("The 3D paint object selection exceeds its budget");
            std::unordered_map<Id,Id> parents;parents.reserve(request.state.graph.objects.size());
            for(const auto& object:request.state.graph.objects)parents.emplace(object.id,object.parent);
            std::unordered_set<Id> selected;
            for(const auto id:request.paint_objects)
                if(!id || !parents.contains(id) || !selected.insert(id).second)
                    return std::unexpected("Invalid or duplicate 3D paint object identity");
            for(const auto& object:request.state.graph.objects) {
                auto current=object.id;
                while(current) {
                    if(selected.contains(current)) {allowed_objects.insert(object.id);break;}
                    const auto found=parents.find(current);
                    if(found==parents.end())return std::unexpected("The 3D paint hierarchy changed");
                    current=found->second;
                }
            }
        }
        ii::render3d::Snapshot snapshot;snapshot.camera=request.camera;snapshot.lights=request.lights;
        snapshot.ambient=request.ambient;snapshot.background=request.background;snapshot.surface_maps=request.surface_maps;
        snapshot.triangles.reserve(static_cast<std::size_t>(triangle_count));
        // The same encoded image may serve both color and numeric-data maps;
        // those interpretations need separate decoded snapshots.
        std::map<std::pair<std::size_t,bool>,std::uint32_t> textures;
        std::size_t texture_pixels=0;
        const auto load_texture=[&](std::size_t index,bool color_map)->std::expected<std::uint32_t,std::string> {
            const auto key=std::pair{index,color_map};
            if(auto found=textures.find(key);found!=textures.end())return found->second;
            if(!request.limits.maximum_texture_pixels || index>=projected->textures.size() ||
               snapshot.textures.size()>=std::numeric_limits<std::uint32_t>::max())
                return std::unexpected("The 3D texture exceeds its budget");
            const auto& encoded=projected->textures[index];ii::image::Limits image_limits;
            image_limits.input_bytes=request.limits.geometry.texture_bytes;
            image_limits.pixel_bytes=request.limits.maximum_texture_pixels>std::numeric_limits<std::size_t>::max()/4 ?
                std::numeric_limits<std::size_t>::max() : request.limits.maximum_texture_pixels*4;
            auto info=ii::image::inspect(encoded.bytes,image_limits);if(!info)return std::unexpected(info.error().message);
            const auto count=std::uint64_t(info->width)*info->height;
            if(count>request.limits.maximum_texture_pixels-texture_pixels || count>request.output.max_work)
                return std::unexpected("The 3D texture exceeds its decoded pixel budget");
            auto decoded=ii::image::decode(encoded.bytes,image_limits);if(!decoded)return std::unexpected(decoded.error().message);
            ii::image::Image image;
            if(color_map) {
                auto converted=ii::image::to_srgb(std::move(*decoded),image_limits);
                if(!converted)return std::unexpected(converted.error().message);image=std::move(*converted);
            } else image=std::move(*decoded);
            if(std::uint64_t(image.width)*image.height!=count || image.rgba.size()!=count*4)
                return std::unexpected("The 3D texture decoder returned inconsistent dimensions");
            ii::render3d::Texture texture{image.width,image.height,{}};texture.pixels.reserve(std::size_t(count));
            const auto component=[&](std::uint8_t byte){return color_map ? linear(byte) : double(byte)/255.;};
            for(std::size_t i=0;i<image.rgba.size();i+=4)texture.pixels.push_back({
                component(image.rgba[i]),component(image.rgba[i+1]),component(image.rgba[i+2]),double(image.rgba[i+3])/255.});
            const auto mapped=static_cast<std::uint32_t>(snapshot.textures.size());
            snapshot.textures.push_back(std::move(texture));texture_pixels+=std::size_t(count);
            textures.emplace(key,mapped);return mapped;
        };
        for (const auto& material:projected->materials) {
            ii::render3d::Material value{{material.base_color[0],material.base_color[1],material.base_color[2],material.base_color[3]}};
            value.double_sided=material.double_sided;
            value.alpha_mode=material.alpha_mode=="MASK" ? ii::render3d::AlphaMode::mask :
                material.alpha_mode=="BLEND" ? ii::render3d::AlphaMode::blend : ii::render3d::AlphaMode::opaque;
            value.alpha_cutoff=material.alpha_cutoff;
            value.roughness=material.roughness;
            if (material.base_color_texture) {
                auto mapped=load_texture(*material.base_color_texture,true);
                if(!mapped)return std::unexpected(mapped.error());value.base_color_texture=*mapped;
            }
            for(const auto kind:{ii::visual::geometry::AuxiliaryTexture::bump,ii::visual::geometry::AuxiliaryTexture::specular_color,
                                 ii::visual::geometry::AuxiliaryTexture::opacity,ii::visual::geometry::AuxiliaryTexture::shininess,
                                 ii::visual::geometry::AuxiliaryTexture::self_illumination,ii::visual::geometry::AuxiliaryTexture::reflectivity,
                                 ii::visual::geometry::AuxiliaryTexture::roughness,ii::visual::geometry::AuxiliaryTexture::depth}) {
                const auto index=static_cast<std::size_t>(kind);
                if(!material.auxiliary_textures[index])continue;
                auto mapped=load_texture(*material.auxiliary_textures[index],
                    kind==ii::visual::geometry::AuxiliaryTexture::self_illumination || kind==ii::visual::geometry::AuxiliaryTexture::specular_color);
                if(!mapped)return std::unexpected(mapped.error());value.auxiliary_textures[index]=*mapped;
            }
            snapshot.materials.push_back(value);
        }
        // Meshes with no material use one explicit default, never an invalid ID.
        const auto fallback=static_cast<std::uint32_t>(snapshot.materials.size());
        if (snapshot.materials.size()>=std::numeric_limits<std::uint32_t>::max()) return std::unexpected("Too many 3D materials");
        snapshot.materials.push_back({{.5,.5,.5,1}});
        for (std::size_t mesh_index=0;mesh_index<meshes->size();++mesh_index) {
            const auto& mesh=(*meshes)[mesh_index];
            if (mesh.indices.size()%3) return std::unexpected("3D mesh is not triangulated");
            for (std::size_t i=0;i<mesh.indices.size();i+=3) {
                const auto authored=mesh.face_materials.empty() ? mesh.material : mesh.face_materials[i/3];
                const auto material=authored ? static_cast<std::uint32_t>(*authored) : fallback;
                const auto flags=mesh.face_attributes.empty() ?
                    std::uint8_t((mesh.texcoords.empty()?0:ii::visual::geometry::mesh_face_uv)|
                                 (mesh.normals.empty()?0:ii::visual::geometry::mesh_face_normal)) : mesh.face_attributes[i/3];
                const auto& surface=snapshot.materials[material];
                const bool textured=surface.base_color_texture || std::ranges::any_of(surface.auxiliary_textures,[](const auto& value){return value.has_value();});
                if (textured && !(flags&ii::visual::geometry::mesh_face_uv))
                    return std::unexpected("The textured 3D face has no UV coordinates");
                const auto point=[&](std::uint32_t index) {const auto& p=mesh.positions[index];return ii::render3d::Vec3{p[0],p[1],p[2]};};
                ii::render3d::Triangle triangle{point(mesh.indices[i]),point(mesh.indices[i+1]),point(mesh.indices[i+2]),material};
                triangle.has_uv=(flags&ii::visual::geometry::mesh_face_uv)!=0;
                if(!request.paint_objects.empty())triangle.paintable=allowed_objects.contains(mesh_owners[mesh_index]);
                if (!request.state.graph.paint_targets.empty()) {
                    const auto selected=selected_targets.find(mesh_owners[mesh_index]);
                    const auto slot=authored.value_or(std::numeric_limits<std::uint32_t>::max());
                    triangle.paintable=triangle.paintable && slot<=std::numeric_limits<std::uint32_t>::max() &&
                        selected!=selected_targets.end() && selected->second.contains(static_cast<std::uint32_t>(slot));
                }
                triangle.has_vertex_normals=(flags&ii::visual::geometry::mesh_face_normal)!=0;
                if (triangle.has_uv) for (std::size_t k=0;k<3;++k) {
                    const auto& uv=mesh.texcoords[mesh.indices[i+k]];triangle.uv[k]={uv[0],uv[1]};
                }
                if (triangle.has_vertex_normals) for (std::size_t k=0;k<3;++k) {
                    const auto& n=mesh.normals[mesh.indices[i+k]];triangle.normals[k]={n[0],n[1],n[2]};
                }
                snapshot.triangles.push_back(triangle);
            }
        }
        return snapshot;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to prepare the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<RasterLayer,std::string> render_scene_3d(const Scene3DRenderRequest& request) {
    try {
        auto snapshot=scene_3d_render_snapshot(request);
        if (!snapshot) return std::unexpected(snapshot.error());
        auto image=ii::render3d::render(*snapshot,request.output);
        if (!image) return std::unexpected(image.error().code==ii::render3d::ErrorCode::limit_exceeded ?
            std::string("3D render work limit: ")+image.error().message : image.error().message);
        if (image->width>std::uint32_t(std::numeric_limits<int>::max()) || image->height>std::uint32_t(std::numeric_limits<int>::max()))
            return std::unexpected("3D render dimensions exceed the raster range");
        RasterLayer result{int(image->width),int(image->height),{}};result.pixels.reserve(std::size_t(image->width)*image->height);
        for (std::size_t i=0;i<image->rgba.size();i+=4) result.pixels.push_back(
            (std::uint32_t(image->rgba[i+3])<<24)|(std::uint32_t(srgb(image->rgba[i]))<<16)|
            (std::uint32_t(srgb(image->rgba[i+1]))<<8)|srgb(image->rgba[i+2]));
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to render the 3D scene");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<ii::render3d::Coverage,std::string> paintable_scene_3d(
        const Scene3DRenderRequest& request,const ii::render3d::Paintability& policy) {
    try {
        auto snapshot=scene_3d_render_snapshot(request);
        if (!snapshot) return std::unexpected(snapshot.error());
        auto result=ii::render3d::paintable_coverage(*snapshot,request.output,policy);
        if (!result) return std::unexpected(result.error().message);
        return std::move(*result);
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to select paintable areas");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native

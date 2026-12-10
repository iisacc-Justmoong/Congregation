#include "Scene3DPrintability.h"
#include <ii3DPrinting>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <vector>

namespace congregation::native {
namespace {
using ii::visual::geometry::Vec3;
struct Bounds { Vec3 lo,hi; };

}

std::expected<void,std::string>
validate_print_solid_inputs(const ii::visual::geometry::Scene& scene,const Scene3DWorkLimits& limits)
{
    try {
        if (!limits.maximum_graph_work || !limits.geometry.meshes || !limits.geometry.output_bytes)
            return std::unexpected("3D printing validation limits are unavailable");
        auto flattened=ii::visual::geometry::flatten(scene,limits.geometry);
        if (!flattened) return std::unexpected(flattened.error().message);
        std::size_t solidCount=0;std::uint64_t work=0;
        for (const auto& mesh:*flattened) {
                // Keep disconnected shells from the same mesh together so the
                // printing validator can recognize its inward cavity surfaces.
                const auto& component=mesh;
                if (solidCount>=limits.geometry.meshes || component.positions.empty() || component.indices.empty())
                    return std::unexpected("The printing solid count exceeds its budget");
                ++solidCount;
                Bounds box{component.positions.front(),component.positions.front()};
                for (const auto& point:component.positions) for (unsigned axis=0;axis<3;++axis) {
                    box.lo[axis]=std::min(box.lo[axis],point[axis]);box.hi[axis]=std::max(box.hi[axis],point[axis]);
                }
                const auto faces=component.indices.size()/3;
                if (faces>limits.maximum_graph_work-work ||
                    component.positions.size()>limits.maximum_graph_work-work-faces)
                    return std::unexpected("The printing topology validation exceeds its work budget");
                work+=faces+component.positions.size();
                if (faces>limits.geometry.output_bytes/256 || component.positions.size()>limits.geometry.output_bytes/128 ||
                    faces*256>limits.geometry.output_bytes-component.positions.size()*128)
                    return std::unexpected("The printing topology proof exceeds its memory budget");
                ii::printing3d::Mesh topology;
                std::map<Vec3,std::uint32_t> welded;
                std::vector<std::uint32_t> remap;remap.reserve(component.positions.size());
                for (const auto& point:component.positions) {
                    const auto position=welded.find(point);
                    if (position!=welded.end()) {remap.push_back(position->second);continue;}
                    if (topology.vertices.size()>=std::numeric_limits<std::uint32_t>::max())
                        return std::unexpected("The printing vertex count exceeds its index range");
                    const auto id=static_cast<std::uint32_t>(topology.vertices.size());
                    welded.emplace(point,id);remap.push_back(id);
                    topology.vertices.push_back({point[0]-box.lo[0],point[1]-box.lo[1],point[2]-box.lo[2]});
                }
                topology.triangles.reserve(faces);
                for (std::size_t i=0;i<component.indices.size();i+=3)
                    topology.triangles.push_back({remap[component.indices[i]],remap[component.indices[i+1]],remap[component.indices[i+2]]});
                const ii::printing3d::Vec3 size{box.hi[0]-box.lo[0],box.hi[1]-box.lo[1],box.hi[2]-box.lo[2]};
                if (!std::isfinite(size.x) || !std::isfinite(size.y) || !std::isfinite(size.z) ||
                    size.x<=0 || size.y<=0 || size.z<=0)
                    return std::unexpected("A printing solid has invalid bounds");
                ii::printing3d::Request request{topology,ii::printing3d::Unit::millimetre,size,{0,0,0},
                    limits.geometry.vertices,limits.geometry.indices/3};
                request.max_shell_tests=static_cast<std::size_t>(std::min<std::uint64_t>(
                    limits.maximum_graph_work-work,std::numeric_limits<std::size_t>::max()));
                if (!request.max_shell_tests) return std::unexpected("The printing shell validation exceeds its work budget");
                auto checked=ii::printing3d::prepare(request);
                if (!checked) return std::unexpected("The printing surface is not a closed oriented manifold: "+checked.error().message);
        }
        if (!solidCount) return std::unexpected("The scene contains no printing solids");
        return {};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to validate the printing solids");}
      catch (const std::exception& e) {return std::unexpected(std::string("Cannot validate the printing solids: ")+e.what());}
}
} // namespace congregation::native

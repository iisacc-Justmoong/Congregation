#pragma once
#include <iiVisualCodec/MeshPrimitives.h>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// Product-owned preset data, loaded from an explicitly supplied resource.
// No geometry object borrows the catalog after a generation call returns.
enum class Scene3DMeshKind { profile,box,sphere,panorama,torus,depth };
struct Scene3DMeshPreset final {
    std::string id,title;
    Scene3DMeshKind kind=Scene3DMeshKind::profile;
    std::uint32_t radial_segments=0,profile_segments=0;
    std::vector<ii::visual::geometry::RevolutionPoint> profile;
    ii::visual::geometry::Vec3 half_size{};
    // The panorama camera starts at the sphere's origin and looks along this
    // caller-owned direction. Other preset kinds do not use this value.
    ii::visual::geometry::Vec3 panorama_direction{};
    double radius=0,tube_radius=0;
    bool cross_layout=false;
    ii::visual::geometry::DepthMeshOptions depth;
};
// Parse and own a bounded catalog. Malformed entries reject the entire value;
// the parser never opens a resource or changes a document.
[[nodiscard]] std::expected<std::vector<Scene3DMeshPreset>,std::string> parse_scene_3d_mesh_presets(std::string_view);
// Generate independently owned mesh data using only the preset and explicit
// SDK limits. The caller controls publication and source lifetime.
[[nodiscard]] std::expected<ii::visual::geometry::Mesh,std::string> generate_scene_3d_mesh(
    const Scene3DMeshPreset&,const ii::visual::geometry::Limits&,
    const ii::visual::image::ImageView* image=nullptr,ii::visual::image::Limits image_limits={});
}

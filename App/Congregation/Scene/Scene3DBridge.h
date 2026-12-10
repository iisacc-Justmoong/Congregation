#pragma once
#include <ii3DScene/Scene.h>
#include <ii3DRender/Render.h>
#include <iiVisualCodec/Asset3D.h>
#include <Layer/RasterLayer.h>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {
// The asset source owns mesh/material/texture values; the graph owns hierarchy
// and local transforms. Neither component holds filesystem or device access.
// Node labels and stable IDs are application-owned and survive graph commands.
struct Scene3DState final {
    std::shared_ptr<const ii::visual::geometry::Scene> source;
    ii::scene3d::Scene graph;
    std::map<ii::scene3d::Id,std::string> labels;
};
// A caller controls memory and the quadratic bound of the scene SDK's current
// hierarchy validation. Input remains borrowed for each synchronous call.
struct Scene3DWorkLimits final {
    ii::visual::geometry::Limits geometry;
    std::size_t maximum_nodes=0;
    std::uint64_t maximum_graph_work=0;
    // Total decoded pixels of all distinct textures used by a render.
    std::size_t maximum_texture_pixels=0;
    // Explicit solid Boolean face-pair and estimated working-memory budgets.
    // Zero permits the caller's existing graph and geometry limits as fallback.
    std::uint64_t maximum_solid_face_pairs=0;
    std::size_t maximum_solid_working_bytes=0;
};
// Decode one explicitly supplied, self-contained asset and detach its scene
// graph. External references are never read from the filesystem. Unsupported
// formats, invalid geometry and exhausted limits return no partial state.
[[nodiscard]] std::expected<Scene3DState,std::string> import_scene_3d(
    std::span<const std::uint8_t>,std::string_view extension,
    const ii::visual::asset3d::ImportOptions&,const Scene3DWorkLimits&);
// Convert a validated graph back to an ordered asset snapshot, retaining mesh
// instances and material values. If requested, node_ids receives the owning
// graph identity for each output node only after a successful projection.
// The caller owns publication, output lifetime and synchronization.
[[nodiscard]] std::expected<ii::visual::geometry::Scene,std::string> project_scene_3d(
    const Scene3DState&,const Scene3DWorkLimits&,std::vector<ii::scene3d::Id>* node_ids=nullptr);
// Encode an owned, self-contained GLB snapshot. No filesystem is accessed;
// the caller chooses if and where the returned bytes are committed.
[[nodiscard]] std::expected<std::vector<std::uint8_t>,std::string> encode_scene_3d(
    const Scene3DState&,const Scene3DWorkLimits&);
// Execute one detached graph transaction. Failure preserves the supplied
// source; labels for newly created groups are provided by the caller.
[[nodiscard]] std::expected<Scene3DState,std::string> edit_scene_3d(
    const Scene3DState&,const ii::scene3d::Command&,const Scene3DWorkLimits&,
    std::string_view new_group_label={});
// Split each selected object's disconnected surfaces into individually
// selectable child objects without changing their world transforms,
// materials, UV seams or unrelated instances. All values are detached;
// the caller controls the selection, limits and eventual publication.
[[nodiscard]] std::expected<Scene3DState,std::string> split_scene_3d(
    const Scene3DState&,std::span<const ii::scene3d::Id>,const Scene3DWorkLimits&);
// Repair projectable open boundaries and union scene solids in world space, retaining
// source-face materials, UVs and normal availability. The returned graph is detached and caller-owned;
// the input is unchanged on failure, including topology or budget rejection.
[[nodiscard]] std::expected<Scene3DState,std::string> unify_scene_3d(
    const Scene3DState&,const Scene3DWorkLimits&);
// Explicit camera policy for fitting a scene. Directions and distances belong
// to the caller; the resulting camera uses normalized metres and +Y up.
struct Scene3DFraming final {
    ii::render3d::Vec3 direction,up;
    double vertical_fov_degrees=0,margin=0,minimum_radius=0,near_fraction=0,far_margin=0;
    std::uint32_t width=0,height=0;
};
[[nodiscard]] std::expected<ii::render3d::Camera,std::string> frame_scene_3d(
    const Scene3DState&,const Scene3DWorkLimits&,const Scene3DFraming&);
// Render a bounded diffuse scene with explicitly supplied camera, lights and
// work limits. Base-color textures are decoded to linear sRGB, sampled with
// repeating UVs and alpha-composited. Output is owned straight-alpha sRGB ARGB.
struct Scene3DRenderRequest final {
    const Scene3DState& state;
    Scene3DWorkLimits limits;
    ii::render3d::Camera camera;
    std::vector<ii::render3d::DirectionalLight> lights;
    double ambient=0;
    ii::render3d::Color background{0,0,0,0};
    ii::render3d::Options output;
    // A sparse projection subsequently charges only nonzero brush rays.
    // Ordinary image and coverage renders retain the full-frame preflight.
    bool sparse_projection=false;
    ii::render3d::SurfaceMapPolicy surface_maps;
    // Optional object or group IDs limit paint to their descendant surfaces;
    // image rendering itself remains unchanged. IDs are borrowed per call.
    std::span<const ii::scene3d::Id> paint_objects;
};
// Materialize the immutable render input once from the bounded scene graph.
// Both color and paintability passes use this identical geometry, camera,
// alpha, UV and texture snapshot; no source object or path is retained.
[[nodiscard]] std::expected<ii::render3d::Snapshot,std::string> scene_3d_render_snapshot(const Scene3DRenderRequest&);
[[nodiscard]] std::expected<RasterLayer,std::string> render_scene_3d(const Scene3DRenderRequest&);
[[nodiscard]] std::expected<ii::render3d::Coverage,std::string> paintable_scene_3d(
    const Scene3DRenderRequest&,const ii::render3d::Paintability&);
} // namespace congregation::native

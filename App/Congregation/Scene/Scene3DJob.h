#pragma once
#include "Scene3DPolicy.h"
#include "Scene3DMeshPresets.h"
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// A detached result owns the scene archive and matching preview. The owner
// publishes both atomically after revalidating its document and selection.
struct Scene3DPrepared final {::RasterLayer preview;std::vector<std::uint8_t> archive;};
// Stable order shared with the explicit initial-map policy. Diffuse edits the
// base-color texture; all other values address an AuxiliaryTexture slot.
enum class Scene3DTextureChannel : std::uint8_t {
    diffuse,bump,specular_color,opacity,shininess,self_illumination,reflectivity,roughness,depth
};
// Selection identities are scoped to the exact decoded archive revision.
enum class Scene3DSelectionEdit {group,ground,pack,split};
// Decode exactly the supplied self-contained file, frame and render the scene,
// then encode a bounded document-owned archive. The supplied canvas geometry,
// policy and bytes remain borrowed only until this synchronous call returns.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_import(
    std::span<const std::uint8_t>,std::string_view extension,std::uint32_t canvas_width,std::uint32_t canvas_height,
    const Scene3DPolicy&);
// Convert an immutable raster to a two-sided textured plane. The original
// straight-alpha pixels become both the initial preview and an owned PNG in
// the scene archive; the caller controls publication and source lifetime.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_postcard(
    const ::RasterLayer&,std::string_view label,const Scene3DPolicy&);
// Turn one source texture into a three-by-three repeating plane while keeping
// the preview dimensions unchanged. Every tile references the same scene-owned
// texture, so subsequent UV painting updates the whole repeating surface.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_tiled_painting(
    const ::RasterLayer&,std::string_view label,const Scene3DPolicy&);
// Use the source raster as a scene-owned texture on a detached preset mesh.
// The returned preview has the source's dimensions so the layer's transform,
// masks and canvas placement remain unchanged when the owner publishes it.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_preset(
    const ::RasterLayer&,const Scene3DMeshPreset&,const Scene3DPolicy&);
// Form a constant-depth, UV-mapped solid from an explicit silhouette and
// matching source colors. The caller chooses the source, selection and future
// publication; all pixel and geometry limits come from the supplied policy.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_extrusion(
    const ::RasterLayer&,std::span<const std::uint8_t> silhouette,std::string_view label,const Scene3DPolicy&);
// Apply one already-rasterized, source-over brush in preview-local pixels to
// the selected scene texture. A disengaged result is a no-op; errors leave
// all input immutable. The caller controls selection coverage, resource policy,
// document ownership, revision checks, publication and undo history.
[[nodiscard]] std::expected<std::optional<Scene3DPrepared>,std::string> prepare_scene_3d_paint(
    std::span<const std::uint8_t>,const ::RasterLayer&,Scene3DTextureChannel,bool erase,const Scene3DPolicy&,
    std::span<const ii::scene3d::Id> paint_objects={});
// Apply a sequence of detached graph commands, then render and encode exactly
// one resulting value. Failure returns no partial mutation; the caller retains
// the archive and chooses whether to publish the returned value.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_edit(
    std::span<const std::uint8_t>,std::span<const ii::scene3d::Command>,std::string_view group_label,
    std::uint32_t width,std::uint32_t height,const Scene3DPolicy&);
// Construct a command grouping every root in an existing detached scene. The
// caller owns the result and decides when to execute it; no ID is reused.
[[nodiscard]] std::expected<ii::scene3d::Group,std::string> group_all_scene_3d(const Scene3DState&);
// Resolve all objects inside the importer's root hierarchy and publish a
// detached group plus its updated preview and archive as one prepared value.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_group_all_scene_3d(
    std::span<const std::uint8_t>,std::string_view label,std::uint32_t width,std::uint32_t height,const Scene3DPolicy&);
// Bake all scene instances into one mesh and prepare one atomic publication.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_unify_scene_3d(
    std::span<const std::uint8_t>,std::uint32_t width,std::uint32_t height,const Scene3DPolicy&);
// Validate a caller-owned object selection, plan one grouped/grounded/packed/split
// transaction and render the resulting scene without modifying the source.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_selection_edit(
    std::span<const std::uint8_t>,Scene3DSelectionEdit,std::span<const ii::scene3d::Id>,
    std::string_view label,std::uint32_t width,std::uint32_t height,const Scene3DPolicy&);
// Combine independent scene archives into one hierarchy, retaining each mesh,
// texture and transform. The active scene supplies the camera and lighting.
// All inputs remain immutable and limits include their combined contents.
[[nodiscard]] std::expected<Scene3DPrepared,std::string> prepare_scene_3d_merge(
    std::span<const std::shared_ptr<const std::vector<std::uint8_t>>> archives,std::size_t active_index,
    std::uint32_t width,std::uint32_t height,const Scene3DPolicy&);
} // namespace congregation::native

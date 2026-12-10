#pragma once
#include "Scene3DArchive.h"
#include <array>
#include <expected>
#include <string_view>

namespace congregation::native {
// Immutable application policy. The owner reads a versioned resource and
// supplies the resulting value to detached jobs; no operation discovers files,
// devices, lighting or unit conventions implicitly.
struct Scene3DPolicy final {
    Scene3DWorkLimits limits;
    ii::visual::asset3d::ImportOptions import;
    Scene3DFraming framing;
    Scene3DView default_view;
    ii::scene3d::GroundPlate plate;
    double ground_height=0,clearance=0;
    std::size_t maximum_archive_bytes=0,maximum_lights=0,maximum_packing_comparisons=0;
    std::uint32_t maximum_preview_edge=0,samples=0;
    std::uint64_t maximum_render_work=0;
    // Bounded contour extraction uses the preview's alpha in document space.
    std::size_t maximum_path_pixels=0,maximum_path_edges=0,maximum_path_commands=0;
    std::uint8_t path_minimum_alpha=0;
    // Explicit surface-angle and texture-sampling limits for the immediate
    // paintable-area selection. Zero dimensions disable this capability.
    ii::render3d::Paintability paintability;
    // Pixel values for a newly created diffuse map followed by the eight
    // AuxiliaryTexture channels. These are explicit product resource policy,
    // not global defaults inside the renderer or image codec.
    std::array<std::array<std::uint8_t,4>,9> initial_paint_map_rgba{};
    std::size_t maximum_paint_samples=0,maximum_paint_touched_pixels=0,maximum_paint_bytes=0;
    std::uint64_t maximum_paint_work=0;
    ii::render3d::SurfaceMapPolicy surface_maps;
    // Uniform silhouette extrusion is separate from grayscale depth relief.
    double extrusion_depth_metres=0;
    std::uint8_t extrusion_minimum_alpha=0;
    std::size_t maximum_extrusion_work=0;
    std::array<float,4> extrusion_side_color{};
};
// Parse borrowed JSON into an owned, validated policy without side effects.
// Invalid values or allocation failure return a diagnostic, not partial state.
[[nodiscard]] std::expected<Scene3DPolicy,std::string_view> parse_scene_3d_policy(std::string_view);
} // namespace congregation::native

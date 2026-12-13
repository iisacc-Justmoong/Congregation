#pragma once
#include "Scene3DBridge.h"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// A detached camera and lighting snapshot accompanies document-owned geometry.
// The caller owns both values and controls serialization and publication.
struct Scene3DView final {
    ii::render3d::Camera camera;
    std::vector<ii::render3d::DirectionalLight> lights;
    double ambient=0;
    ii::render3d::Color background{0,0,0,0};
};
struct Scene3DArchive final {Scene3DState state;Scene3DView view;};
// Encode one versioned little-endian archive with a self-contained scene.
// Version 3 retains graph identities, paint targets and independent material
// maps; the decoder also accepts version 2 and legacy GLB-based version 1.
// The maximum is caller-supplied and includes every byte of the envelope.
[[nodiscard]] std::expected<std::vector<std::uint8_t>,std::string> encode_scene_archive(
    const Scene3DArchive&,const Scene3DWorkLimits&,std::size_t maximum_bytes,std::size_t maximum_lights);
// Validate all sizes and finite values before decoding the GLB. Inputs are
// borrowed only for the call; no external file or ambient state is accessed.
[[nodiscard]] std::expected<Scene3DArchive,std::string> decode_scene_archive(
    std::span<const std::uint8_t>,const Scene3DWorkLimits&,std::size_t maximum_bytes,std::size_t maximum_lights);
} // namespace congregation::native

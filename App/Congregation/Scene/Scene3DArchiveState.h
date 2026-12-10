#pragma once
#include "Scene3DBridge.h"
#include <expected>
#include <span>
#include <vector>

namespace congregation::native {
// Version-2 and version-3 archive payloads. Version 3 includes independent
// auxiliary material maps; version 2 decodes with those maps absent. Limits cover every stored mesh,
// material, texture, graph identity and painting target. Neither operation
// accesses files or retains input; malformed data yields no partial scene.
[[nodiscard]] std::expected<std::vector<std::uint8_t>,std::string> encode_scene_archive_state(
    const Scene3DState&,const Scene3DWorkLimits&,std::size_t maximum_bytes);
[[nodiscard]] std::expected<Scene3DState,std::string> decode_scene_archive_state(
    std::span<const std::uint8_t>,const Scene3DWorkLimits&,std::size_t maximum_bytes,unsigned version=3);
} // namespace congregation::native

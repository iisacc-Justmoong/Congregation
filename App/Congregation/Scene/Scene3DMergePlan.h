#pragma once
#include <iiSharedCanvas>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// A detached merge request owns immutable source handles and layer identities.
// The document owner must revalidate it before publishing the prepared output.
struct Scene3DMergePlan final {
    std::vector<std::string> layers,assets;
    std::vector<std::shared_ptr<const std::vector<std::uint8_t>>> archives;
    std::size_t active_index=0;
    std::uint32_t width=0,height=0;
};
// Select compatible visible 3D layers on the same transformed canvas. Locks,
// masks, animation or incompatible transforms are rejected without mutation.
// The caller controls the maximum number of layers and serializes access.
[[nodiscard]] std::expected<Scene3DMergePlan,std::string> plan_scene_3d_merge(
    const iiSharedCanvas::Document&,std::span<const std::string>,std::string_view active,std::size_t maximum_layers);
} // namespace congregation::native

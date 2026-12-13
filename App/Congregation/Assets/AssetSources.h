#pragma once

#include "Assets/AssetTree.h"
#include <array>
#include <cstdlib>

namespace congregation::native {

// The inspector has two independent sources and must retain each tree's state.
enum class AssetSource { actor, society };

struct AssetLocation final {
    std::filesystem::path root;
    std::string error;
};
using ActorTemplateLocation = AssetLocation;

// Resolve the iiActorObject public resource contract against caller-provided
// roots. An explicit override is authoritative, including when unavailable.
inline ActorTemplateLocation actor_template_location(const std::filesystem::path& configured,
                                                     const std::filesystem::path& bundle_resources,
                                                     const std::filesystem::path& sdk_prefix) {
    namespace fs = std::filesystem;
    const auto available = [](const fs::path& path) {
        std::error_code ec;
        return path.is_absolute() && fs::is_directory(path, ec) && !ec;
    };
    if (!configured.empty()) {
        if (available(configured)) return {configured.lexically_normal(), {}};
        return {{}, "Configured iiActorObject templates are unavailable"};
    }
    for (const auto& root : {bundle_resources / "iiActorObject/templates",
                             sdk_prefix / "share/iiActorObject/templates"})
        if (available(root)) return {root.lexically_normal(), {}};
    return {{}, "iiActorObject templates are unavailable"};
}

// Apply the iiSDK installation convention after checking an explicit override
// and the app bundle. The installed prefix can also be configured independently.
inline ActorTemplateLocation discover_actor_templates(const std::filesystem::path& bundle_resources) {
    const char* override_root = std::getenv("IIACTOROBJECT_TEMPLATE_ROOT");
    const char* configured_prefix = std::getenv("IIACTOROBJECT_SDK_PREFIX");
    const char* home = std::getenv("HOME");
#ifdef _WIN32
    if (!home || !*home) home = std::getenv("USERPROFILE");
#endif
    const auto prefix = configured_prefix && *configured_prefix ? std::filesystem::path(configured_prefix) :
        home && *home ? std::filesystem::path(home) / ".local/SDK/iiActorObject" : std::filesystem::path{};
    return actor_template_location(override_root && *override_root ? std::filesystem::path(override_root) : std::filesystem::path{},
                                   bundle_resources, prefix);
}

// Each source owns its own expansion state and cached directory contents.
class AssetSources final {
  public:
    [[nodiscard]] AssetTree& tree(AssetSource source) { return trees_[index(source)]; }
    [[nodiscard]] const AssetTree& tree(AssetSource source) const { return trees_[index(source)]; }
  private:
    static constexpr std::size_t index(AssetSource source) { return source == AssetSource::actor ? 0 : 1; }
    std::array<AssetTree, 2> trees_;
};

} // namespace congregation::native

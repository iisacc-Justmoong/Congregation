#pragma once

#include <Canvas/ScannedPhotoPlan.h>
#include <expected>
#include <string_view>

namespace congregation::native {
// Parse caller-owned resource bytes without file access or global settings.
// Only the complete versioned schema and finite, mutually consistent limits
// are accepted. The returned policy is detached and can be used concurrently.
[[nodiscard]] std::expected<ScannedPhotoLimits,std::string_view>
parse_scanned_photo_policy(std::string_view);
} // namespace congregation::native

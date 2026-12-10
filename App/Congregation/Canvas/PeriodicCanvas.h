#pragma once
#include <cmath>
#include <cstdint>
#include <optional>

namespace congregation::native {
// Maps a finite coordinate to [0, extent), including negative positions.
// Callers own the period and input; invalid values never produce coordinates.
[[nodiscard]] inline std::optional<double> periodic_coordinate(double value,double extent) noexcept {
    if (!std::isfinite(value) || !std::isfinite(extent) || extent<=0) return {};
    auto wrapped=std::fmod(value,extent);
    if (wrapped<0) wrapped+=extent;
    return wrapped<extent ? wrapped : 0.;
}
// Exact integer equivalent, used for projected brush samples. The origin and
// extent are caller-supplied and the intermediate arithmetic cannot overflow.
[[nodiscard]] inline std::int32_t periodic_pixel(std::int32_t value,std::int32_t origin,std::int32_t extent) noexcept {
    const auto shifted=std::int64_t(value)-origin;
    const auto remainder=shifted%extent;
    return static_cast<std::int32_t>(origin+(remainder<0 ? remainder+extent : remainder));
}
} // namespace congregation::native

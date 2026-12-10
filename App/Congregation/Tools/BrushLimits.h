#pragma once

#include <cstdint>

namespace congregation::native {
// Photoshop accepts an image-defined brush tip up to 2,500 pixels on either
// axis. The tool can therefore select that tip at its original diameter; the
// underlying paint engine independently validates its own larger hard limit.
inline constexpr std::uint32_t sampled_brush_tip_maximum = 2500;
inline constexpr double brush_size_maximum = sampled_brush_tip_maximum;
} // namespace congregation::native

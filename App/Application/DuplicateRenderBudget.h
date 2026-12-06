#pragma once

#include <iiSharedCanvas>
#include <cstdint>

namespace congregation::native {
// The caller chooses limits for retained rendered frames. Pixel and byte
// limits include the frame objects as well as their RGBA payloads; these are
// input bounds, not a promise about all transient renderer allocations.
struct DuplicateRenderLimits {
    std::uint64_t max_retained_bytes = 256ULL * 1024 * 1024;
    std::uint64_t max_pixels = 64ULL * 1024 * 1024;
};

// Validate the complete animation before allocating or rendering. Division
// checks precede multiplication, so malformed dimensions cannot wrap around
// either budget. This pure query owns no files, callbacks or document state.
[[nodiscard]] constexpr bool duplicate_render_fits(std::uint64_t width, std::uint64_t height,
                                                    std::uint64_t frames, DuplicateRenderLimits limits) noexcept
{
    if (!width || !height || !frames || width > limits.max_pixels / height) return false;
    const auto pixels = width * height;
    if (frames > limits.max_pixels / pixels) return false;
    constexpr auto overhead = std::uint64_t{sizeof(iiSharedCanvas::FrameRenderResult)};
    if (limits.max_retained_bytes < overhead || pixels > (limits.max_retained_bytes - overhead) / 4) return false;
    const auto frame_bytes = overhead + pixels * 4;
    return frames <= limits.max_retained_bytes / frame_bytes;
}
} // namespace congregation::native

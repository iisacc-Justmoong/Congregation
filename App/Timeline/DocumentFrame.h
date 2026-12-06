#pragma once
#include <cstdint>

namespace congregation::native {
// Select the frame actually displayed for a playhead in a half-open document
// range. The caller supplies both values, retains all state and serializes any
// subsequent edit. Negative input and an empty range map safely to zero; the
// document owner still rejects edits when it has no valid frames.
[[nodiscard]] constexpr std::uint32_t displayed_document_frame(int requested,
                                                                std::uint32_t frame_count) noexcept {
    if (requested <= 0 || frame_count == 0) return 0;
    const auto frame = static_cast<std::uint32_t>(requested);
    return frame < frame_count ? frame : frame_count - 1;
}
} // namespace congregation::native

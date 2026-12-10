#pragma once

#include <iiSharedCanvas>
#include <memory>

namespace congregation::native {
// Immutable pixel-selection identities are borrowed for a single owner-thread
// comparison. Shared ownership keeps the previous selection alive across the
// document callback; neither identity grants document mutation authority.
struct PixelSelectionIdentity final {
    std::shared_ptr<const iiSharedCanvas::RasterMask> dense;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled;
};

// A nonempty replacement selection restores its own outline. Clearing a
// selection or changing only the selected layer preserves the user's choice.
// This value-only decision has no effects and is safe for concurrent callers
// when the supplied immutable masks retain their normal ownership contract.
[[nodiscard]] inline bool selection_edges_should_restore(
    const PixelSelectionIdentity& before, const PixelSelectionIdentity& after) noexcept
{
    return (after.dense || after.tiled) &&
           (before.dense != after.dense || before.tiled != after.tiled);
}
} // namespace congregation::native

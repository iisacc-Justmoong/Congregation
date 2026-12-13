#pragma once

#include "GenerationJob.h"
#include "Canvas/SelectionEdgesPolicy.h"
#include <iiSharedCanvas>
#include <expected>
#include <string>

namespace congregation::native {
// Convert one bounded, detached composite and immutable selection to the
// SDK's straight-alpha source contract. Domain coordinates belong to the
// snapshot, and the caller owns synchronization and all returned pixels.
[[nodiscard]] std::expected<GenerationSource, std::string> prepare_generation_selection(
    iiSharedCanvas::CanvasRegion domain, iiSharedCanvas::CanvasRegion region,
    std::vector<std::uint8_t> rgba, const PixelSelectionIdentity& selection,
    std::size_t maximum_pixels);
}

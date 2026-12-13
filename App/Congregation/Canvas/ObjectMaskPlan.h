#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace congregation::native {

// One caller-owned, source-region-sized object mask and its explicitly chosen
// identity. Coverage is borrowed only for the planning call and is copied into
// immutable sparse document-coordinate storage before a result is returned.
struct ObjectMaskGroup final {
    std::string id, name;
    iiSharedCanvas::RasterMask coverage;
};

// The document and input span remain owned and synchronized by the caller.
// maximum_pixels bounds aggregate raster input work across all objects;
// tile_limits bound the combined sparse coverage of the resulting groups.
struct ObjectMaskPlanRequest final {
    const iiSharedCanvas::Document& document;
    std::string_view layer_id;
    iiSharedCanvas::CanvasRegion region;
    std::span<const ObjectMaskGroup> objects;
    std::size_t maximum_objects = 0, maximum_pixels = 0;
    iiSharedCanvas::TiledMaskLimits tile_limits{};
};

// Plan independent empty mask groups immediately above one existing sibling
// layer. The returned relationship value owns the masks and is not published;
// the document owner must validate staleness and commit it as one history edit.
// Missing or locked targets, invalid masks, limits and allocation failures
// return an error without changing the input. An empty result is a no-op.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations, std::string>
plan_object_mask_groups(const ObjectMaskPlanRequest& request);

} // namespace congregation::native

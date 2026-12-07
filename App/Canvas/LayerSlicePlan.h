#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// Limits are owned by the caller. Frame and pixel allowances are shared by
// all slices in a request; partition work is charged by the SDK layout.
struct LayerSliceBudgets final {
    std::uint64_t maximum_frames, maximum_pixels;
    std::size_t maximum_slices, maximum_layout_work;
};

// These detached values own their IDs and half-open document-space bounds.
// The owner decides their lifetime and how to display or snap to them.
struct DerivedLayerSlice final {
    std::string id, layer_id;
    iiSharedCanvas::CanvasRegion bounds;
};
struct DerivedLayerSlices final {
    std::vector<DerivedLayerSlice> layers;
    std::vector<iiSharedCanvas::CanvasRegion> automatic;
};

// Validate the selected layer's entire supported timeline, then return a
// detached relation edit. The caller supplies a unique ID and serializes the
// immutable document until return; no history, pixels or external state are
// touched. Empty or unsupported content and exhausted budgets fail atomically.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations,std::string>
plan_new_layer_slice(const iiSharedCanvas::Document&,std::string_view layer_id,
                     std::string slice_id,const LayerSliceBudgets&);

// Remove only slice relationships from a detached copy; the caller owns the
// history transaction and must reject stale document revisions before commit.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations,std::string>
plan_clear_layer_slices(const iiSharedCanvas::Document&);

// Recompute all stored slice bounds across active document frames, then ask
// the SDK for the unoccupied finite-canvas partition. Results retain no source
// storage. Excluded layers are omitted before measuring, and automatic regions
// are recalculated around the remaining slices. Missing/empty/unsupported content or exceeded work returns an
// error without publishing a partial layout. No I/O or global state is used.
[[nodiscard]] std::expected<DerivedLayerSlices,std::string>
derive_layer_slices(const iiSharedCanvas::Document&,const LayerSliceBudgets&,
                    std::span<const std::string> excluded_layer_ids = {});
} // namespace congregation::native

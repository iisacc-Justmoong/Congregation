#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace congregation::native {

// The owner serializes access to this borrowed document for the duration of
// detachment. Every work limit is supplied explicitly; the request retains no
// window, file, model or mutable document authority after return.
struct SemanticSelectionSnapshotRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    std::uint32_t maximum_dimension;
    std::size_t maximum_pixels;
    std::uint64_t maximum_snapshot_bytes;
};

// The detached value belongs to the caller and can be transferred to a worker.
// It does not contain the live document's history cursor or editing session.
struct SemanticSelectionSnapshot final {
    iiSharedCanvas::Document document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
};

// Clone and validate a bounded frame without changing the borrowed source or
// accessing filesystem, UI or model resources. This operation is synchronous
// and can allocate both serialized and decoded representations; owners should
// provide conservative budgets and move rendering/inference to their worker.
[[nodiscard]] std::expected<SemanticSelectionSnapshot, std::string_view>
prepare_semantic_selection_snapshot(const SemanticSelectionSnapshotRequest& request);

} // namespace congregation::native

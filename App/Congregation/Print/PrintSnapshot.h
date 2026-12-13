#pragma once
#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <string_view>

namespace congregation::native {
// The document and region are borrowed only during preparation. The caller
// serializes edits and supplies explicit render and serialization budgets.
struct PrintSnapshotRequest final {
    const iiSharedCanvas::Document& document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
    std::uint64_t maximum_pixels;
    std::uint64_t maximum_snapshot_bytes;
};
// A detached document value can move to a worker without retaining any view,
// mutable document owner, history cursor, file handle or GUI authority.
struct PrintDocumentSnapshot final {
    iiSharedCanvas::Document document;
    iiSharedCanvas::FrameIndex frame;
    iiSharedCanvas::CanvasRegion region;
};
// Clone and validate the exact request without mutating input or accessing a
// filesystem or printer. Budget and codec failures return no partial copy.
[[nodiscard]] std::expected<PrintDocumentSnapshot,std::string_view>
prepare_print_snapshot(const PrintSnapshotRequest&);
} // namespace congregation::native

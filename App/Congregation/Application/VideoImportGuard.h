#pragma once
#include <iiSharedCanvas>
#include <cstdint>
#include <filesystem>
#include <string>

namespace congregation::native {
// A value-owned snapshot of the requester; it retains no document, file,
// callback or authority. The owner serializes observations and execution.
struct VideoImportTicket final {
    std::filesystem::path document;
    std::uint64_t revision=0,generation=0;
    iiSharedCanvas::FrameIndex frame=0;
    iiSharedCanvas::CanvasRegion canvas;
    std::string layer;
};
// Reject an asynchronous file choice whenever the source context or owner
// interaction changed. This comparison is pure and does not open the path.
[[nodiscard]] inline bool video_import_ticket_is_current(const VideoImportTicket& request,
        const VideoImportTicket& current,bool interacting) noexcept {
    return !interacting && !request.document.empty() && request.document==current.document &&
        request.revision==current.revision && request.generation==current.generation &&
        request.frame==current.frame && request.canvas==current.canvas && request.layer==current.layer;
}
} // namespace congregation::native

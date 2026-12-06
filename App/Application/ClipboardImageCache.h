#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace congregation::native {

// The owner computes the digest from the exact native clipboard bytes. These
// values carry no operating-system authority and can be compared without IO.
struct ClipboardImageFingerprint final {
    std::string media_type;
    std::string sha256;
    std::size_t byte_count = 0;
    bool operator==(const ClipboardImageFingerprint&) const = default;
};

// A detached displacement from the source canvas origin to the copied image.
// The wider coordinate keeps every difference between two int32 origins
// representable; owners may compare and transfer it without clipboard IO.
struct ClipboardImageOffset final {
    std::int64_t x = 0, y = 0;
    bool operator==(const ClipboardImageOffset&) const = default;
};

// These pure calculations use only caller-supplied coordinates. The absolute
// conversion rejects values outside the document coordinate range, without
// retaining inputs or touching a document, clipboard or shared state.
[[nodiscard]] ClipboardImageOffset clipboard_relative_origin(
    iiSharedCanvas::CanvasOrigin image, iiSharedCanvas::CanvasOrigin canvas) noexcept;
[[nodiscard]] std::optional<iiSharedCanvas::CanvasOrigin> clipboard_absolute_origin(
    ClipboardImageOffset offset, iiSharedCanvas::CanvasOrigin canvas) noexcept;

// Pixel ownership belongs to the application session. No operating-system
// clipboard or document retains a reference to this independent snapshot.
struct CachedClipboardImage final {
    ::RasterLayer pixels;
    ClipboardImageFingerprint fingerprint;
    std::optional<ClipboardImageOffset> relative_origin;
};
struct ClipboardImageCache final {
    std::optional<CachedClipboardImage> image;
};

// Consumes only caller-owned values. Invalid data and a pixel allocation over
// the explicit capacity produce no cache; publication remains with the owner.
[[nodiscard]] std::optional<CachedClipboardImage> prepare_clipboard_image(
    ::RasterLayer pixels, ClipboardImageFingerprint fingerprint, std::size_t maximum_bytes,
    std::optional<ClipboardImageOffset> relative_origin = std::nullopt);

// The owner serializes lookup and purge. A matching result borrows the cache
// only until the next mutation; a mismatch discards stale owned image data.
[[nodiscard]] const ::RasterLayer* resolve_cached_clipboard_image(
    ClipboardImageCache& cache, const std::optional<ClipboardImageFingerprint>& current) noexcept;

// Releases only this explicitly writable cache and returns its pixel capacity
// in bytes. It is idempotent and has no document or operating-system effects.
[[nodiscard]] std::size_t purge_clipboard_image(ClipboardImageCache& cache) noexcept;

} // namespace congregation::native

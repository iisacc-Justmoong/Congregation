#include "ClipboardImageCache.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace congregation::native {
namespace {
// The digest is a caller-supplied identity for already exported bytes, not
// authority to inspect or modify the operating-system clipboard.
bool valid_fingerprint(const ClipboardImageFingerprint& value) noexcept {
    return value.media_type.starts_with("image/") && value.byte_count > 0 && value.sha256.size() == 64 &&
           std::ranges::all_of(value.sha256, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
}

ClipboardImageOffset clipboard_relative_origin(iiSharedCanvas::CanvasOrigin image,
                                                iiSharedCanvas::CanvasOrigin canvas) noexcept {
    return {std::int64_t(image.x) - canvas.x, std::int64_t(image.y) - canvas.y};
}

std::optional<iiSharedCanvas::CanvasOrigin> clipboard_absolute_origin(
    ClipboardImageOffset offset, iiSharedCanvas::CanvasOrigin canvas) noexcept {
    const auto fits = [](std::int64_t value, std::int32_t origin) {
        return value >= std::int64_t(std::numeric_limits<std::int32_t>::min()) - origin &&
               value <= std::int64_t(std::numeric_limits<std::int32_t>::max()) - origin;
    };
    if (!fits(offset.x, canvas.x) || !fits(offset.y, canvas.y)) return std::nullopt;
    return iiSharedCanvas::CanvasOrigin{std::int32_t(offset.x + canvas.x),
                                       std::int32_t(offset.y + canvas.y)};
}

std::optional<CachedClipboardImage> prepare_clipboard_image(
    ::RasterLayer pixels, ClipboardImageFingerprint fingerprint, std::size_t maximum_bytes,
    std::optional<ClipboardImageOffset> relative_origin) {
    if (pixels.width <= 0 || pixels.height <= 0 || !valid_fingerprint(fingerprint)) return std::nullopt;
    const auto width = static_cast<std::size_t>(pixels.width), height = static_cast<std::size_t>(pixels.height);
    if (height > std::numeric_limits<std::size_t>::max() / width || width * height != pixels.pixels.size() ||
        pixels.pixels.capacity() > maximum_bytes / sizeof(std::uint32_t)) return std::nullopt;
    return CachedClipboardImage{std::move(pixels), std::move(fingerprint), relative_origin};
}

const ::RasterLayer* resolve_cached_clipboard_image(
    ClipboardImageCache& cache, const std::optional<ClipboardImageFingerprint>& current) noexcept {
    if (!cache.image) return nullptr;
    if (!current || cache.image->fingerprint != *current) {
        cache.image.reset();
        return nullptr;
    }
    return &cache.image->pixels;
}

std::size_t purge_clipboard_image(ClipboardImageCache& cache) noexcept {
    if (!cache.image) return 0;
    const auto capacity = cache.image->pixels.pixels.capacity();
    const auto bytes = capacity > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t)
        ? std::numeric_limits<std::size_t>::max() : capacity * sizeof(std::uint32_t);
    cache.image.reset();
    return bytes;
}
} // namespace congregation::native

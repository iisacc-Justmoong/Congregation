#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>

namespace congregation::native {
// The caller owns the tile, optional selection and document-space domain and
// keeps them immutable for the duration of the request. At most one selection
// is permitted; an absent selection covers the complete supplied domain.
struct PatternTilingRequest final {
    const ::RasterLayer& tile;
    iiSharedCanvas::CanvasRegion domain;
    const iiSharedCanvas::RasterMask* dense_selection = nullptr;
    const iiSharedCanvas::TiledMask* tiled_selection = nullptr;
    std::size_t maximum_samples = 0;
    // An optional active-canvas origin fixes the tile phase independently of
    // the domain used to address a document-wide selection mask.
    std::optional<iiSharedCanvas::CanvasOrigin> pattern_origin;
};
struct TiledPattern final {
    iiSharedCanvas::CanvasRegion region;
    ::RasterLayer pixels;
};

// Repeat a color tile from the supplied origin (or the domain's origin) and multiply its alpha by the
// supplied selection. The result owns its pixels; invalid input or excessive
// work produces an error without changing caller data. No file, document,
// native window or shared mutable state is accessed by this synchronous call.
[[nodiscard]] std::expected<TiledPattern, std::string>
tile_pattern(const PatternTilingRequest& request);
} // namespace congregation::native

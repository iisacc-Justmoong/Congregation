#pragma once

#include <iiGUI>
#include <expected>
#include <map>
#include <memory>
#include <string>

namespace congregation::native {
// Weak ownership keeps cache entries from extending the lifetime of either
// the caller's source raster or a previously presented image. The owning view
// serializes use and may discard the cache at any time without changing output.
struct CanvasMirrorCache final {
    struct Entry final {
        std::weak_ptr<const ii::gui::RasterImage> source;
        std::weak_ptr<const ii::gui::RasterImage> reflected;
    };
    std::map<const ii::gui::RasterImage*, Entry> entries;
};

// Return an independent scene mirrored around the caller-provided viewport.
// The borrowed input stays unchanged and glyphs remain readable; image pixels,
// image crops, text clips and placement are reflected together. Only the cache
// may be changed. Invalid geometry, failed image allocation or invalid image
// data returns an error without accessing a window, document or system state.
[[nodiscard]] std::expected<ii::gui::WidgetDrawing, std::string>
mirror_canvas_drawing(const ii::gui::WidgetDrawing& source, double viewport_width,
                      CanvasMirrorCache& cache);
} // namespace congregation::native

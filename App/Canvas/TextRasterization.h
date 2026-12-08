#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <string>

namespace congregation::native {
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
// The caller owns the text, canvas dimensions and pixel budget. The native
// text service resolves fonts and returns an independent preview; no document,
// history or UI state is retained. Failures leave the caller's values intact.
[[nodiscard]] std::expected<::RasterLayer,std::string> render_text_layer(
    const iiSharedCanvas::TextRasterSource&,int width,int height,std::size_t maximum_pixels);
#endif
}

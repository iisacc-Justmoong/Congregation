#pragma once

#include <iiSharedCanvas>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {

// Project one borrowed layer and frame into standalone SVG for the explicitly
// supplied canvas region. A bounded detached render supplies raster fallback;
// the source must remain stable for this synchronous call. The result owns its
// text and warnings. No document, history, clipboard or file is changed.
[[nodiscard]] std::expected<iiSharedCanvas::SelectedLayerSvgResult, std::string> layer_svg_export(
    const iiSharedCanvas::Document&, std::string_view layer_id, iiSharedCanvas::FrameIndex,
    iiSharedCanvas::CanvasRegion);

} // namespace congregation::native

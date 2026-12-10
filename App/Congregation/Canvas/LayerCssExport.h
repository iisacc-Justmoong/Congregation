#pragma once

#include <iiSharedCanvas>
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {

// Project one explicitly identified layer and frame to detached CSS data.
// The document remains caller-owned and must not be mutated concurrently.
// Missing content, an invalid frame or unsupported extent returns an error;
// representational losses are retained in the successful SDK result. This
// function never accesses a clipboard, file, global state or document history.
[[nodiscard]] std::expected<iiSharedCanvas::LayerCssResult, std::string> layer_css_export(
    const iiSharedCanvas::Document&, std::string_view layer_id, iiSharedCanvas::FrameIndex);

} // namespace congregation::native

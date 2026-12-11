#pragma once

#include "GenerationJob.h"
#include <iiSharedCanvas>
#include <expected>
#include <string>

namespace congregation::native {
class Artwork;

// The caller owns and serializes Artwork and must revalidate its document,
// selection and model tickets before publishing. This consumes detached
// pixels and applies one undoable edit without reading a model or the network.
// Invalid or incomplete results leave the document unchanged.
[[nodiscard]] std::expected<void, std::string> apply_generation_result(
    Artwork& artwork, GenerationJobResult result, int origin_x, int origin_y,
    iiSharedCanvas::FrameIndex frame);
}

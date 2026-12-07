#pragma once
#include "ProofPreviewResources.h"
#include "Canvas/ColorModeConversion.h"
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// An immutable window-owned snapshot. ICC bytes and limits are injected from
// verified resources; subsequent conversion performs no file or system lookup.
struct ColorModeResources final {
    iiColorManager::ProfileData rgb,gray,cmyk,lab,linear_rgb,linear_gray;
    ColorModeConversionLimits limits;
};
// Parse the versioned policy and generate the requested Gray and D50 Lab ICC
// profiles in isolated color-manager contexts. The proof snapshot supplies the
// already validated RGB and CMYK profiles. Failure publishes no resources.
[[nodiscard]] std::expected<ColorModeResources,std::string>
make_color_mode_resources(std::string_view,const ProofPreviewResources&);
// Keep an existing working profile for depth-only changes. Other transitions
// use the caller's configured profile; the document owns the resulting bytes.
[[nodiscard]] std::expected<iiSharedCanvas::DocumentColorEncoding,std::string>
color_mode_encoding(const iiSharedCanvas::Document&,iiSharedCanvas::DocumentColorModel,
                    iiSharedCanvas::DocumentSampleDepth,const ColorModeResources&);
} // namespace congregation::native

#pragma once

#include "Canvas/LayerSliceBudget.h"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>

namespace congregation::native {
// Allocate no system identity: search the borrowed document's finite slice
// namespace deterministically and return an owned unused value, or no value
// when its explicitly supplied capacity is exhausted.
[[nodiscard]] inline std::optional<std::string> next_layer_slice_identity(
    const iiSharedCanvas::Document& document,std::size_t maximum_slices) {
    if (document.relations.slices.size()>=maximum_slices) return std::nullopt;
    for (std::size_t n=1;n<=document.relations.slices.size()+1;++n) {
        auto id="slice-"+std::to_string(n);
        if (std::ranges::none_of(document.relations.slices,[&](const auto& slice){return slice.id==id;})) return id;
    }
    return std::nullopt;
}

struct LayerSliceMenuState final {
    bool create=false, clear=false, view=false, locked=false;
    friend bool operator==(const LayerSliceMenuState&,const LayerSliceMenuState&)=default;
};

// This inexpensive preflight never scans pixels or guesses complex bounds;
// the actual transaction performs the complete budgeted validation. The
// owner supplies idle and document availability and rechecks before dispatch.
[[nodiscard]] inline LayerSliceMenuState layer_slice_menu_state(
    const iiSharedCanvas::Document& document,std::span<const std::string> selected,
    bool mask_selected,bool idle,bool document_available,std::size_t maximum_slices,bool locked=false) {
    LayerSliceMenuState result;
    result.locked=locked;
    result.view=document_available && document.canvasMode==iiSharedCanvas::CanvasMode::Finite;
    result.clear=document_available && idle && !locked && !document.relations.slices.empty();
    if (!document_available || !idle || locked || mask_selected || selected.size()!=1 ||
        document.relations.slices.size()>=maximum_slices) return result;
    const auto* layer=iiSharedCanvas::findLayer(document,selected.front());
    result.create=layer && iiSharedCanvas::layerRole(*layer)==iiSharedCanvas::LayerRole::Artwork &&
        std::ranges::none_of(document.relations.slices,[&](const auto& slice){return slice.layerId==selected.front();});
    return result;
}
} // namespace congregation::native

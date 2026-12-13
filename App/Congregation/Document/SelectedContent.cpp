#include "Document/SelectedContent.h"
#include "Canvas/Artwork.h"
#include "Document/DocumentChange.h"
#include <algorithm>

namespace congregation::native {
SelectedContent describe_selected_content(const Artwork& artwork, iiSharedCanvas::FrameIndex frame,
                                          std::uint64_t document_generation) {
    SelectedContent result;
    result.document_generation = document_generation;
    result.frame = frame;
    result.layer_id = artwork.selected();
    result.dense_mask = artwork.selection_mask_handle();
    result.tiled_mask = artwork.tiled_selection_handle();
    if (const auto* layer = iiSharedCanvas::findLayer(artwork.document(), result.layer_id))
        if (const auto* asset = iiSharedCanvas::resolveAssetAt(artwork.document(), *layer, frame))
            result.asset_id = iiSharedCanvas::assetId(*asset);
    return result;
}
bool visit_selected_content(const Artwork& artwork, const SelectedContent& selected,
                            const SelectedContentVisitor& visitor, std::uint64_t document_generation) {
    if (!visitor || !(selected == describe_selected_content(artwork, selected.frame, document_generation))) return false;
    const auto* layer = iiSharedCanvas::findLayer(artwork.document(), selected.layer_id);
    const auto* asset = layer ? iiSharedCanvas::resolveAssetAt(artwork.document(), *layer, selected.frame) : nullptr;
    if (!layer && !selected.dense_mask && !selected.tiled_mask) return false;
    visitor({&artwork.document(), layer, asset, selected.dense_mask, selected.tiled_mask, selected.frame});
    return true;
}
bool selected_content_affected(const SelectedContent& selected, const DocumentChange& change) noexcept {
    if (change.kind == DocumentChangeKind::selection ||
        (selected.layer_id.empty() && !selected.dense_mask && !selected.tiled_mask)) return false;
    // A pixel mask can be consumed against the composite, so another layer's
    // pixels may change the selected result even when the active layer did not.
    if ((selected.dense_mask || selected.tiled_mask) && change.kind == DocumentChangeKind::pixels) return true;
    if (change.kind == DocumentChangeKind::reset || change.geometry ||
        (!change.layer.empty() && change.layer == selected.layer_id) ||
        (!change.asset.empty() && change.asset == selected.asset_id)) return true;
    if (change.impact) {
        return (!selected.layer_id.empty() && std::ranges::find(change.impact->layers, selected.layer_id) != change.impact->layers.end()) ||
               (!selected.asset_id.empty() && std::ranges::find(change.impact->assets, selected.asset_id) != change.impact->assets.end()) ||
               (!selected.asset_id.empty() && std::ranges::any_of(change.impact->pixels,
                   [&](const auto& patch) { return patch.asset == selected.asset_id; }));
    }
    return change.layer.empty() && change.asset.empty();
}
} // namespace congregation::native

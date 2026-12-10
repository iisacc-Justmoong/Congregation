#include "Artwork.h"
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#include <Shared/Data.h>
#include <cmath>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;
bool Artwork::replace_text_layer(::RasterLayer pixels,TextRasterSource source,std::uint64_t expected_revision) {
#if !CONGREGATION_LAYER_SLICE_API
    (void)pixels;(void)source;(void)expected_revision;
    return fail("Editable text sources are unavailable in this SDK kit");
#else
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || selected_nodes_include_group() ||
        revision()!=expected_revision || selected_layers().size()!=1)
        return fail("The selected text layer changed or is unavailable");
    const auto* layer=findLayer(draft_,selected_);
    const auto* current=layer ? staticLayerSource(*layer) : nullptr;
    const auto* original=current ? findRasterAsset(draft_,current->assetId) : nullptr;
    if (!layer || !std::holds_alternative<StaticBitmapLayer>(*layer) || !original || !original->textSource ||
        draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None || pixels.width<=0 || pixels.height<=0 ||
        std::uint64_t(pixels.width)*std::uint64_t(pixels.height)!=pixels.pixels.size() ||
        pixels.pixels.size()>history_budget_/8)
        return fail("Select an unlocked text layer within the editing budget");
    try {
        const auto old_id=current->assetId,new_id=uuid(),layer_id=selected_;
        auto properties=layerProperties(*layer);
        std::shared_ptr<const NativeRasterColor> native;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (draft_.colorEncoding) {
            auto converted=prepare_native_color_source(*draft_.colorEncoding,new_id,pixels,history_budget_);
            if (!converted) return fail(converted.error());
            pixels=std::move(converted->pixels);native=std::move(converted->nativeColor);
        }
#else
        if (draft_.colorEncoding) return fail("Native color text editing is unavailable in this SDK kit");
#endif
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertTextRasterAsset(new_id,std::move(pixels),std::move(source)).ok()) return false;
            if (native) {
                auto* inserted=findRasterAsset(draft_,new_id);if (!inserted) return false;
                inserted->nativeColor=std::move(native);
            }
            if (!editor.replaceLayer(layer_id,StaticBitmapLayer{std::move(properties),StaticSource{new_id}}).ok()) return false;
            if (findAsset(draft_,old_id) && assetReferences(draft_,old_id).empty() && !editor.removeAsset(old_id).ok()) return false;
            return true;
        },{DocumentChangeKind::structure},true);
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to replace text content");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
#endif
}
} // namespace congregation::native
#endif

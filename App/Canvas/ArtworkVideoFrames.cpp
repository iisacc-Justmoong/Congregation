#include "Artwork.h"
#include <iiFileProvider>
#include <algorithm>
#include <limits>
#include <map>
#include <new>
#include <set>
#include <utility>

namespace congregation::native {
using namespace iiSharedCanvas;

// Shift only the selected layer's keyframe ownership, not global time or
// property animation. The map is a detached plan; shared assets remain owned by
// the document and are removed only after their last reference disappears.
bool Artwork::edit_video_frame(VideoFrameOperation operation, FrameIndex frame)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    if (operation != VideoFrameOperation::insert_blank && operation != VideoFrameOperation::duplicate &&
        operation != VideoFrameOperation::remove) return fail("Unknown video frame operation");
    try {
        const auto selected=selected_layers();
        if (selected.size()!=1 || selected.front()!=selected_) return fail("Select one video layer");
        const auto* item=findLayer(draft_,selected_);
        const auto* video=item ? std::get_if<DynamicBitmapLayer>(item) : nullptr;
        if (!video || !video->properties.frameRange) return fail("Select an exposed dynamic bitmap layer");
        if (draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
            return fail("Unlock the video layer before editing frames");
        const auto range=*video->properties.frameRange;
        if (frame<range.firstFrame || frame>range.lastFrame || frame>=draft_.timeline.frameCount)
            return fail("The playhead is outside the video layer");
        if (operation==VideoFrameOperation::remove && range.firstFrame==range.lastFrame)
            return fail("A video layer must retain at least one frame");
        const auto* source=resolveAssetAt(draft_,*item,frame);
        const auto* bitmap=source ? std::get_if<RasterAsset>(source) : nullptr;
        const auto* chunks=source ? std::get_if<ChunkedRasterAsset>(source) : nullptr;
        if (!bitmap && !chunks) return fail("The video frame has no supported bitmap");
        const std::string current_asset=assetId(*source);
        std::string following_asset;
        if (operation==VideoFrameOperation::remove && frame<range.lastFrame) {
            const auto* next=resolveAssetAt(draft_,*item,frame+1);
            if (!next || (!std::holds_alternative<RasterAsset>(*next) &&
                          !std::holds_alternative<ChunkedRasterAsset>(*next)))
                return fail("The following frame has no supported bitmap");
            following_asset=assetId(*next);
        }
        std::map<FrameIndex,std::string> original;
        std::set<std::string> previous_assets;
        for (const auto& owner : draft_.frames) for (const auto& key : owner.keyframes) if (key.layerId==selected_) {
            if (!findRasterAsset(draft_,key.assetId) && !findChunkedRasterAsset(draft_,key.assetId))
                return fail("A video frame has unsupported content");
            if (!original.emplace(owner.index,key.assetId).second) return fail("The video has duplicate frame owners");
            previous_assets.insert(key.assetId);
        }
        if (original.empty() || original.begin()->first!=0) return fail("The video frame owner is invalid");
        const bool inserting=operation!=VideoFrameOperation::remove;
        std::uint64_t end_count=draft_.timeline.frameCount;
        if (inserting) {
            end_count=std::max(end_count,std::uint64_t(range.lastFrame)+2);
            for (const auto& [index,id] : original)
                if ((operation==VideoFrameOperation::insert_blank && index>=frame) ||
                    (operation==VideoFrameOperation::duplicate && index>frame))
                    end_count=std::max(end_count,std::uint64_t(index)+2);
            if (end_count>std::numeric_limits<FrameIndex>::max()) return fail("The video timeline cannot be extended");
        }
        std::map<FrameIndex,std::string> planned;
        for (const auto& [index,id] : original) {
            if (operation==VideoFrameOperation::insert_blank)
                planned.emplace(index>=frame ? FrameIndex(index+1) : index,id);
            else if (operation==VideoFrameOperation::duplicate)
                planned.emplace(index>frame ? FrameIndex(index+1) : index,id);
            else if (index<frame) planned.emplace(index,id);
            else if (index>frame) planned.emplace(FrameIndex(index-1),id);
        }
        std::string blank_asset;
        if (operation==VideoFrameOperation::insert_blank) {
            if (recovery_.empty()) return fail("The video editing session is unavailable");
            const auto session=iiFileProvider::native::sha256(path_text(recovery_));
            for (std::size_t n=0;n<65536 && blank_asset.empty();++n) {
                auto candidate="blank-video-frame-"+session+"-"+std::to_string(file_.revision())+"-"+std::to_string(n);
                if (!findAsset(draft_,candidate) && !findAudioAsset(draft_,candidate)) blank_asset=std::move(candidate);
            }
            if (blank_asset.empty()) return fail("Cannot allocate a video frame identity");
            planned[frame]=blank_asset;
            planned[FrameIndex(frame+1)]=current_asset;
        } else if (operation==VideoFrameOperation::remove && frame<range.lastFrame) {
            planned[frame]=following_asset;
        }
        std::vector<KeyframePlacement> keys; keys.reserve(planned.size());
        for (const auto& [index,id] : planned) keys.push_back({index,id});
        auto updated_range=range;
        if (inserting) ++updated_range.lastFrame; else --updated_range.lastFrame;
        // The sparse representation has no finite allocation or canvas-sized
        // backing store. Its empty tile set is the transparent blank frame.
        const bool sparse=chunks!=nullptr;
        const auto width=bitmap ? bitmap->pixels.width : 0, height=bitmap ? bitmap->pixels.height : 0;
        if (operation==VideoFrameOperation::insert_blank && !sparse &&
            (width<=0 || height<=0 || std::uint64_t(width)*std::uint64_t(height)>64ULL*1024*1024))
            return fail("The blank frame exceeds the finite bitmap budget");
        return edit([&](DocumentEditor& editor) {
            try {
            if (end_count>draft_.timeline.frameCount && !editor.setFrameCount(static_cast<FrameIndex>(end_count)).ok()) return false;
            if (!blank_asset.empty()) {
                const auto created=sparse ? editor.insertChunkedRasterAsset({blank_asset,{}}) :
                    editor.insertRasterAsset(blank_asset,makeRasterLayer(width,height,0));
                if (!created.ok()) return false;
            }
            if (!editor.setKeyframedSource(selected_,std::move(keys)).ok()) return false;
            if (!editor.setLayerFrameRange(selected_,updated_range).ok()) return false;
            for (const auto& id : previous_assets)
                if (findAsset(draft_,id) && assetReferences(draft_,id).empty() && !editor.removeAsset(id).ok()) return false;
            return true;
            } catch (...) {
                // Artwork::edit owns rollback of both partial asset changes
                // and history state when a detached plan cannot be applied.
                return false;
            }
        }, {DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); (void)bind(); return fail("Insufficient memory to edit video frames");
    } catch (const std::exception& error) {
        restore_draft(); (void)bind(); return fail(error.what());
    }
}
} // namespace congregation::native

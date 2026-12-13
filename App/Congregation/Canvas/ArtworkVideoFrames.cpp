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

#if CONGREGATION_LAYER_SLICE_API
bool Artwork::publish_video_replacement(VideoAsset replacement,std::string_view source_layer,
                                        std::uint64_t expected_revision,std::uint64_t expected_generation)
{
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || selected_nodes_include_group() || revision()!=expected_revision ||
        history_generation()!=expected_generation || selected_layers().size()!=1 || selected_!=source_layer)
        return fail("The document or video selection changed; choose the footage again");
    try {
        if (const auto* dynamic=findDynamicBitmapLayer(draft_,selected_)) {
            if (!dynamic->properties.frameRange || dynamic->originalFrames.empty() || replacement.frames.empty() ||
                !replacement.frameRate.numerator || !replacement.frameRate.denominator ||
                !draft_.timeline.frameRate.numerator || !draft_.timeline.frameRate.denominator ||
                draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
                return fail("Select an unlocked video layer with preserved original frames");
            const auto range=*dynamic->properties.frameRange;
            const std::uint64_t exposure=std::uint64_t(range.lastFrame)-range.firstFrame+1;
            const auto maximum=std::min<std::uint64_t>(SerializationLimits{}.maximumTotalVideoFrameMappings,history_budget_/64);
            if (!maximum || exposure>maximum || replacement.frames.size()>maximum)
                return fail("The replacement exceeds the video frame work budget");
            const auto numerator=std::uint64_t(replacement.frameRate.numerator)*draft_.timeline.frameRate.denominator;
            const auto denominator=std::uint64_t(replacement.frameRate.denominator)*draft_.timeline.frameRate.numerator;
            const auto whole=numerator/denominator,remainder=numerator%denominator;
            std::map<FrameIndex,std::string> keys;
            std::set<std::string> previous_assets;
            for (const auto& owner:draft_.frames) for (const auto& key:owner.keyframes)
                if (key.layerId==selected_) {keys.emplace(owner.index,key.assetId);previous_assets.insert(key.assetId);}
            for (const auto& entry:dynamic->originalFrames) previous_assets.insert(entry.assetId);
            if (dynamic->sourceFootage) for (const auto& id:dynamic->sourceFootage->frames) previous_assets.insert(id);
            if (keys.empty() || keys.begin()->first!=0) return fail("The video frame owner is invalid");
            const auto before=keys;
            const auto held=[&](FrameIndex position)->std::string {
                const auto next=before.upper_bound(position);
                return next==before.begin() ? std::string{} : std::prev(next)->second;
            };
            std::vector<std::string> ids;ids.reserve(replacement.frames.size());
            std::size_t candidate_index=0;
            for (std::size_t i=0;i<replacement.frames.size();++i) {
                std::string candidate;
                while (candidate_index<replacement.frames.size()+65536) {
                    auto value="replacement-frame-"+std::to_string(expected_revision)+"-"+std::to_string(candidate_index++);
                    if (!findAsset(draft_,value) && !findAudioAsset(draft_,value)) {candidate=std::move(value);break;}
                }
                if (candidate.empty()) return fail("Video frame identities are exhausted");
                ids.push_back(std::move(candidate));
            }
            keys.erase(keys.lower_bound(range.firstFrame),keys.upper_bound(range.lastFrame));
            std::vector<DynamicVideoOriginal> originals;
            std::uint64_t source=0,error=0,offset=0;std::string previous_content;
            while (source<replacement.frames.size()) {
                if (offset>=maximum || offset>std::numeric_limits<FrameIndex>::max())
                    return fail("The replacement duration exceeds the video frame work budget");
                if (originals.empty() || originals.back().assetId!=ids[std::size_t(source)])
                    originals.push_back({static_cast<FrameIndex>(offset),ids[std::size_t(source)]});
                if (offset<exposure) {
                    const auto position=FrameIndex(std::uint64_t(range.firstFrame)+offset);
                    const auto* oldOriginal=dynamicVideoOriginalAt(*dynamic,position);
                    if (!oldOriginal) return fail("The original video frame is unavailable");
                    auto content=held(position);
                    if (content==*oldOriginal) content=ids[std::size_t(source)];
                    else {
                        const auto* edited=findRasterAsset(draft_,content);
                        if (!edited || edited->scene3D || edited->pixels.width!=replacement.frames.front().width ||
                            edited->pixels.height!=replacement.frames.front().height)
                            return fail("The replacement dimensions must match every edited video frame");
                    }
                    if (!offset || content!=previous_content) keys[position]=content;
                    previous_content=std::move(content);
                }
                ++offset;
                if (whole>std::numeric_limits<std::uint64_t>::max()-source)
                    return fail("The replacement timing exceeds the supported range");
                source+=whole;
                if (source>=replacement.frames.size()) break;
                if (remainder && error>=denominator-remainder) {error-=denominator-remainder;++source;}
                else error+=remainder;
            }
            if (offset<exposure) return fail("The replacement is too short for the layer's existing exposure");
            if (range.lastFrame<draft_.timeline.frameCount-1 && !keys.contains(FrameIndex(range.lastFrame+1)))
                keys.emplace(FrameIndex(range.lastFrame+1),held(FrameIndex(range.lastFrame+1)));
            std::vector<KeyframePlacement> placements;placements.reserve(keys.size());
            for (auto& [position,id]:keys) placements.push_back({position,std::move(id)});
            auto updated=*dynamic;updated.originalFrames=std::move(originals);
            updated.sourceFootage=DynamicVideoFootage{replacement.frameRate,ids};const auto layer_id=selected_;
            return edit([&](DocumentEditor& editor) {
                for (std::size_t i=0;i<replacement.frames.size();++i)
                    if (!editor.insertRasterAsset(ids[i],std::move(replacement.frames[i])).ok()) return false;
                draft_.formatVersion.minor=CurrentFormatMinor;
                if (!editor.replaceLayer(layer_id,std::move(updated)).ok() ||
                    !editor.setKeyframedSource(layer_id,std::move(placements)).ok()) return false;
                for (const auto& id:previous_assets)
                    if (findAsset(draft_,id) && assetReferences(draft_,id).empty() && !editor.removeAsset(id).ok()) return false;
                return true;
            },{DocumentChangeKind::structure});
        }
        const auto* layer=findVideoLayer(draft_,selected_);
        const auto* source=layer ? std::get_if<StaticSource>(&layer->source) : nullptr;
        const auto* old=source ? findVideoAsset(draft_,source->assetId) : nullptr;
        if (!layer || !old || replacement.frames.empty() ||
            replacement.frames.size()>std::numeric_limits<FrameIndex>::max() ||
            !replacement.frameRate.numerator || !replacement.frameRate.denominator ||
            draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
            return fail("Select an unlocked source video layer and valid footage");
        const auto count=replacement.frames.size();
        const auto end=layer->playback.sourceOutFrame.value_or(static_cast<FrameIndex>(count));
        if (end>count || layer->playback.sourceInFrame>=end ||
            std::ranges::any_of(layer->playback.frameMap,[&](const auto& frame) {
                return frame && (*frame<layer->playback.sourceInFrame || *frame>=end);
            })) return fail("The replacement is too short for the layer's existing frame mapping");
        if (!layer->playback.editedFrames.empty() &&
            (old->frames.empty() || replacement.frames.front().width!=old->frames.front().width ||
             replacement.frames.front().height!=old->frames.front().height))
            return fail("The replacement dimensions must match the edited video frames");
        const auto previous=source->assetId,layer_id=selected_;
        std::string next;
        for (std::size_t n=1;n<=65536;++n) {
            auto candidate="replacement-video-"+std::to_string(expected_revision)+"-"+std::to_string(n);
            if (!findAsset(draft_,candidate) && !findAudioAsset(draft_,candidate)) {next=std::move(candidate);break;}
        }
        if (next.empty()) return fail("Video asset identities are exhausted");
        auto updated=*layer;updated.source=StaticSource{next};replacement.id=next;
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertVideoAsset(std::move(replacement)).ok() ||
                !editor.replaceLayer(layer_id,std::move(updated)).ok()) return false;
            return !assetReferences(draft_,previous).empty() || editor.removeAsset(previous).ok();
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to replace video footage");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}

bool Artwork::restore_video_frames(std::optional<FrameIndex> frame,std::uint64_t expected_revision)
{
    if (selected_nodes_include_group()) return fail("Select an individual video layer");
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || revision()!=expected_revision ||
        selected_layers().size()!=1) return fail("Select one video layer and finish the current interaction");
    try {
        if (const auto* dynamic=findDynamicBitmapLayer(draft_,selected_)) {
            if (!dynamic->properties.frameRange || dynamic->originalFrames.empty() ||
                draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
                return fail("The selected layer has no preserved original video frames");
            const auto range=*dynamic->properties.frameRange;
            if (frame && (*frame<range.firstFrame || *frame>range.lastFrame))
                return fail("The playhead is outside the video layer");
            std::map<FrameIndex,std::string> keys;
            std::set<std::string> previous_assets;
            for (const auto& owner:draft_.frames) for (const auto& key:owner.keyframes)
                if (key.layerId==selected_) {keys.emplace(owner.index,key.assetId);previous_assets.insert(key.assetId);}
            if (keys.empty() || keys.begin()->first!=0) return fail("The video frame owner is invalid");
            const auto before=keys;
            const auto held=[&](FrameIndex position)->std::string {
                auto next=before.upper_bound(position);
                return next==before.begin() ? std::string{} : std::prev(next)->second;
            };
            const auto differs=[&](FrameIndex position) {
                const auto* original=dynamicVideoOriginalAt(*dynamic,position);
                return original && held(position)!=*original;
            };
            bool changed=frame ? differs(*frame) : differs(range.firstFrame);
            if (!frame && !changed) {
                for (const auto& original:dynamic->originalFrames)
                    if (original.offset<=range.lastFrame-range.firstFrame &&
                        differs(FrameIndex(range.firstFrame+original.offset))) {changed=true;break;}
                if (!changed) for (const auto& [position,id]:before)
                    if (position>=range.firstFrame && position<=range.lastFrame && differs(position)) {changed=true;break;}
            }
            if (!changed) {error_.clear();return true;}
            if (frame) {
                const auto* original=dynamicVideoOriginalAt(*dynamic,*frame);
                if (!original) return fail("The original video frame is unavailable");
                keys[*frame]=*original;
                if (*frame<draft_.timeline.frameCount-1 && !keys.contains(FrameIndex(*frame+1)))
                    keys.emplace(FrameIndex(*frame+1),held(FrameIndex(*frame+1)));
            } else {
                keys.erase(keys.lower_bound(range.firstFrame),keys.upper_bound(range.lastFrame));
                for (const auto& original:dynamic->originalFrames)
                    if (original.offset<=range.lastFrame-range.firstFrame)
                        keys[FrameIndex(range.firstFrame+original.offset)]=original.assetId;
                if (range.lastFrame<draft_.timeline.frameCount-1 && !keys.contains(FrameIndex(range.lastFrame+1)))
                    keys.emplace(FrameIndex(range.lastFrame+1),held(FrameIndex(range.lastFrame+1)));
            }
            std::vector<KeyframePlacement> placements;placements.reserve(keys.size());
            for (auto& [position,id]:keys) placements.push_back({position,std::move(id)});
            return edit([&](DocumentEditor& editor) {
                if (!editor.setKeyframedSource(selected_,std::move(placements)).ok()) return false;
                for (const auto& asset:previous_assets)
                    if (findAsset(draft_,asset) && assetReferences(draft_,asset).empty() && !editor.removeAsset(asset).ok()) return false;
                return true;
            },{DocumentChangeKind::structure});
        }
        const auto* video=findVideoLayer(draft_,selected_);
        if (!video || draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
            return fail("Select an unlocked source video layer");
        const auto range=video->properties.frameRange.value_or(LayerFrameRange{0,draft_.timeline.frameCount-1});
        if (frame && (*frame<range.firstFrame || *frame>range.lastFrame))
            return fail("The playhead is outside the video layer");
        auto playback=video->playback;
        std::set<std::string> released;
        const auto remove=[&](const VideoFrameOverride& entry) {
            const bool match=!frame || entry.offset==*frame-range.firstFrame;
            if (match) released.insert(entry.assetId);
            return match;
        };
        std::erase_if(playback.editedFrames,remove);
        if (released.empty()) {error_.clear();return true;}
        return edit([&](DocumentEditor& editor) {
            if (!editor.setVideoPlayback(selected_,std::move(playback)).ok()) return false;
            for (const auto& asset:released)
                if (findAsset(draft_,asset) && assetReferences(draft_,asset).empty() && !editor.removeAsset(asset).ok()) return false;
            return true;
        },{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to restore video frames");}
      catch (const std::exception& error) {restore_draft();bind();return fail(error.what());}
}
#endif

// Shift only the selected layer's keyframe ownership, not global time or
// property animation. The map is a detached plan; shared assets remain owned by
// the document and are removed only after their last reference disappears.
bool Artwork::edit_video_frame(VideoFrameOperation operation, FrameIndex frame)
{
    if (selected_nodes_include_group()) return fail("Select an individual video layer");
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active() || layer_mask_selected()) return fail("Finish the current interaction first");
    if (operation != VideoFrameOperation::insert_blank && operation != VideoFrameOperation::duplicate &&
        operation != VideoFrameOperation::remove) return fail("Unknown video frame operation");
    try {
        const auto selected=selected_layers();
        if (selected.size()!=1 || selected.front()!=selected_) return fail("Select one video layer");
        const auto* item=findLayer(draft_,selected_);
#if defined(CONGREGATION_VIDEO_SOURCE_FRAME_API) && CONGREGATION_VIDEO_SOURCE_FRAME_API
        if (item && std::holds_alternative<VideoLayer>(*item)) {
            // Plan indices against the detached document: original pixels and
            // other layers sharing this asset remain owned by the document.
            const auto source_operation=operation==VideoFrameOperation::insert_blank
                ? VideoSourceFrameOperation::insertBlank
                : operation==VideoFrameOperation::duplicate ? VideoSourceFrameOperation::duplicate
                                                            : VideoSourceFrameOperation::remove;
            const auto maximum=std::min<std::uint64_t>(SerializationLimits{}.maximumTotalVideoFrameMappings,
                history_budget_/sizeof(std::optional<FrameIndex>));
            auto planned=VideoSourceFramePlanner{}.execute(draft_,selected_,source_operation,frame,
                                                            static_cast<std::size_t>(maximum));
            if (!planned.ok()) return fail(planned.error);
            DocumentHistoryLimits limits; limits.maximumBytes=history_budget_;
            DocumentHistory transaction(draft_,limits);
            const auto applied=transaction.applyVideoSourceFrames(planned.plan,"Edit video frame");
            if (!applied.ok() || !applied.changed) {
                restore_draft(); bind();
                return fail(applied.ok() ? "Video frame edit did not change the document" : std::string(applied.message()));
            }
            // Artwork owns publication and durable undo; the temporary SDK
            // history never outlives the already validated draft mutation.
            return commit(selected_,std::nullopt,{DocumentChangeKind::structure});
        }
#endif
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
#if CONGREGATION_LAYER_SLICE_API
        // Baselines follow the selected layer's exposure, independently of
        // current painted assets. A duplicate keeps the original of its source
        // frame; an inserted blank owns a new transparent original.
        std::map<FrameIndex,std::string> baselines,updated_baselines;
        for (const auto& entry:video->originalFrames) {
            baselines.emplace(entry.offset,entry.assetId);previous_assets.insert(entry.assetId);
        }
        if (!baselines.empty()) {
            const auto offset=FrameIndex(frame-range.firstFrame);
            const auto held_original=[&](FrameIndex position)->std::string {
                auto next=baselines.upper_bound(position);
                return next==baselines.begin() ? std::string{} : std::prev(next)->second;
            };
            for (const auto& [position,id]:baselines) {
                if (operation!=VideoFrameOperation::remove && position==std::numeric_limits<FrameIndex>::max() &&
                    ((operation==VideoFrameOperation::insert_blank && position>=offset) ||
                     (operation==VideoFrameOperation::duplicate && position>offset)))
                    return fail("Original video frame positions cannot be extended");
                if (operation==VideoFrameOperation::insert_blank)
                    updated_baselines.emplace(position>=offset ? FrameIndex(position+1) : position,id);
                else if (operation==VideoFrameOperation::duplicate)
                    updated_baselines.emplace(position>offset ? FrameIndex(position+1) : position,id);
                else if (position<offset) updated_baselines.emplace(position,id);
                else if (position>offset) updated_baselines.emplace(FrameIndex(position-1),id);
            }
            if (operation==VideoFrameOperation::insert_blank) {
                updated_baselines[offset]=blank_asset;
                updated_baselines[FrameIndex(offset+1)]=held_original(offset);
            } else if (operation==VideoFrameOperation::remove && frame<range.lastFrame)
                updated_baselines[offset]=held_original(FrameIndex(offset+1));
        }
#endif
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
#if CONGREGATION_LAYER_SLICE_API
            if (inserting && !editor.setLayerFrameRange(selected_,updated_range).ok()) return false;
            if (!baselines.empty()) {
                const auto* current=findDynamicBitmapLayer(draft_,selected_);if (!current) return false;
                auto replacement=*current;replacement.originalFrames.clear();
                replacement.originalFrames.reserve(updated_baselines.size());
                for (auto& [position,id]:updated_baselines) replacement.originalFrames.push_back({position,std::move(id)});
                if (!editor.replaceLayer(selected_,std::move(replacement)).ok()) return false;
            }
            if (!inserting && !editor.setLayerFrameRange(selected_,updated_range).ok()) return false;
#else
            if (!editor.setLayerFrameRange(selected_,updated_range).ok()) return false;
#endif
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

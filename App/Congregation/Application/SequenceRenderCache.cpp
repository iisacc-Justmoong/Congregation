#include "SequenceRenderCache.h"
#include <iiFileProvider>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace congregation::native {
static_assert(sizeof(float)==sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559,
              "Sequence audio artifacts require IEEE-754 binary32 samples");
namespace {
bool safe_token(std::string_view token) noexcept {
    return !token.empty() && token.size()<=160 && std::ranges::all_of(token,[](unsigned char c) {
        return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-';
    });
}
void append_u32(std::string& bytes,std::uint32_t value) {
    for (unsigned n=0;n<4;++n) bytes.push_back(static_cast<char>((value>>(8*n))&255));
}
void append_u64(std::string& bytes,std::uint64_t value) {
    for (unsigned n=0;n<8;++n) bytes.push_back(static_cast<char>((value>>(8*n))&255));
}
std::uint64_t read_u64(std::string_view bytes,std::size_t offset) noexcept {
    std::uint64_t value=0;
    for (unsigned n=0;n<8;++n) value|=std::uint64_t(static_cast<unsigned char>(bytes[offset+n]))<<(8*n);
    return value;
}
std::uint32_t read_u32(std::string_view bytes,std::size_t offset) noexcept {
    std::uint32_t value=0;
    for (unsigned n=0;n<4;++n) value|=std::uint32_t(static_cast<unsigned char>(bytes[offset+n]))<<(8*n);
    return value;
}
} // namespace

void discard_sequence_audio(const std::filesystem::path& root,const SequenceAudioArtifact& artifact) noexcept {
    if (!root.is_absolute() || !safe_token(artifact.file.token)) return;
    try {(void)iiFileProvider::native::File::remove(root/artifact.file.token);} catch (...) {}
}

std::expected<SequenceAudioArtifact,std::string> render_sequence_audio_batch(const SequenceAudioBatchRequest& request) {
    if (!request.private_directory.is_absolute() || !safe_token(request.token) || request.document_id.empty() ||
        request.revision.empty() || request.sequence_id.empty() || request.ticks.duration<=0 ||
        request.frames.begin<0 || request.frames.end<=request.frames.begin || request.maximum_new_bytes<20)
        return std::unexpected("Invalid sequence audio artifact authority");
    bool created=false;
    try {
        auto audio=render_sequence_audio({request.document,request.sequence_id,request.ticks,request.policy,request.cancelled});
        if (!audio) return std::unexpected(audio.error());
        if (!audio->channels || !audio->sample_rate || audio->samples.empty() || audio->samples.size()%audio->channels ||
            audio->samples.size()>(std::numeric_limits<std::size_t>::max()-20)/4 ||
            audio->samples.size()>(request.maximum_new_bytes-20)/4)
            return std::unexpected("The sequence audio preview exceeds its file budget");
        std::string bytes;bytes.reserve(20+audio->samples.size()*4);bytes.append("CSA1",4);
        append_u32(bytes,audio->sample_rate);append_u32(bytes,audio->channels);
        append_u64(bytes,audio->samples.size()/audio->channels);
        for (std::size_t i=0;i<audio->samples.size();++i) {
            if ((i&65535U)==0 && request.cancelled && request.cancelled())
                return std::unexpected("Sequence audio rendering was cancelled");
            append_u32(bytes,std::bit_cast<std::uint32_t>(audio->samples[i]));
        }
        SequenceAudioArtifact artifact{{request.token,iiFileProvider::native::sha256(bytes),std::uint64_t(bytes.size())},
            request.document_id,request.revision,request.sequence_id,request.ticks,request.frames};
        iiFileProvider::native::File::create(request.private_directory/request.token,bytes);created=true;
        if (request.cancelled && request.cancelled()) {
            discard_sequence_audio(request.private_directory,artifact);
            return std::unexpected("Sequence audio rendering was cancelled");
        }
        return artifact;
    } catch (const std::exception& error) {
        if (created) try {(void)iiFileProvider::native::File::remove(request.private_directory/request.token);} catch (...) {}
        return std::unexpected(std::string("Cannot render sequence audio cache: ")+error.what());
    } catch (...) {
        if (created) try {(void)iiFileProvider::native::File::remove(request.private_directory/request.token);} catch (...) {}
        return std::unexpected("Cannot render sequence audio cache");
    }
}

std::expected<void,std::string> adopt_sequence_audio(SequenceRenderCache& cache,const SequenceAudioArtifact& artifact,
                                                     std::uint64_t maximum_bytes) {
    try {
        if (!safe_token(artifact.file.token) || artifact.file.digest.size()!=64 || artifact.file.bytes<20 ||
            artifact.document.empty() || artifact.revision.empty() || artifact.sequence.empty() || artifact.ticks.duration<=0 ||
            artifact.frames.begin<0 || artifact.frames.end<=artifact.frames.begin || cache.stored_bytes>maximum_bytes ||
            artifact.file.bytes>maximum_bytes-cache.stored_bytes || cache.artifacts.contains(artifact.file.token) ||
            std::ranges::any_of(cache.audio_artifacts,[&](const auto& item){return item.file.token==artifact.file.token;}))
            return std::unexpected("Invalid or duplicate sequence audio artifact");
        auto next=cache;next.audio_artifacts.push_back(artifact);next.stored_bytes+=artifact.file.bytes;
        cache=std::move(next);return {};
    } catch (const std::exception& error) {return std::unexpected(std::string("Cannot publish sequence audio cache: ")+error.what());}
}

std::expected<SequenceAudio,std::string> read_sequence_audio_artifact(const std::filesystem::path& root,
    const SequenceAudioArtifact& artifact,std::size_t maximum_frames) {
    if (!root.is_absolute() || !safe_token(artifact.file.token) || !maximum_frames || artifact.file.bytes<20 ||
        maximum_frames>(std::numeric_limits<std::uint64_t>::max()-20)/8 ||
        artifact.file.bytes>20+std::uint64_t(maximum_frames)*8)
        return std::unexpected("Invalid sequence audio artifact or frame budget");
    try {
        const auto bytes=iiFileProvider::native::File::read(root/artifact.file.token,artifact.file.bytes);
        if (bytes.size()!=artifact.file.bytes || bytes.substr(0,4)!="CSA1" ||
            iiFileProvider::native::sha256(bytes)!=artifact.file.digest)
            return std::unexpected("The sequence audio artifact changed or is incomplete");
        const auto rate=read_u32(bytes,4),channels=read_u32(bytes,8);const auto frames=read_u64(bytes,12);
        if (rate<8000 || rate>192000 || (channels!=1 && channels!=2) || !frames || frames>maximum_frames ||
            frames>(std::numeric_limits<std::size_t>::max()-20)/(channels*4) || 20+frames*channels*4!=bytes.size())
            return std::unexpected("The sequence audio artifact has an invalid format");
        SequenceAudio audio{artifact.ticks,rate,channels,{}};audio.samples.reserve(std::size_t(frames)*channels);
        for (std::size_t i=0;i<std::size_t(frames)*channels;++i) {
            const auto value=std::bit_cast<float>(read_u32(bytes,20+i*4));
            if (!std::isfinite(value)) return std::unexpected("The sequence audio artifact contains an invalid sample");
            audio.samples.push_back(value);
        }
        return audio;
    } catch (const std::exception& error) {return std::unexpected(std::string("Cannot read sequence audio artifact: ")+error.what());}
}
namespace {
std::expected<std::string,std::string> encode(const RasterLayer& frame,std::uint64_t remaining) {
    if (frame.width<=0 || frame.height<=0 ||
        std::uint64_t(frame.width)*std::uint64_t(frame.height)!=frame.pixels.size() ||
        frame.pixels.size()>(std::numeric_limits<std::size_t>::max()-12)/4 ||
        frame.pixels.size()>(std::numeric_limits<std::uint64_t>::max()-12)/4 ||
        12+std::uint64_t(frame.pixels.size())*4>remaining)
        return std::unexpected("Sequence render output exceeds its file budget");
    std::string data;data.reserve(12+frame.pixels.size()*4);data.append("CSF1",4);
    append_u32(data,std::uint32_t(frame.width));append_u32(data,std::uint32_t(frame.height));
    for (auto pixel:frame.pixels) append_u32(data,pixel);
    return data;
}
}

std::expected<iiTimelineRender::FrameRange,std::string> sequence_render_frame_range(
    const SequenceProjection& sequence,iiSharedCanvas::TimelineTickRange range,std::size_t maximum_frames) {
    if (!maximum_frames || sequence.duration_ticks<=0 || range.duration<=0 ||
        sequence.start_ticks>std::numeric_limits<std::int64_t>::max()-sequence.duration_ticks ||
        range.start<sequence.start_ticks || range.start>std::numeric_limits<std::int64_t>::max()-range.duration ||
        range.start+range.duration>sequence.start_ticks+sequence.duration_ticks)
        return std::unexpected("The sequence render range is invalid");
    const auto lower_bound=[&](std::int64_t target) {
        std::uint64_t low=0,high=std::uint64_t(std::numeric_limits<int>::max());
        while (low<high) {
            const auto middle=low+(high-low)/2;
            const auto tick=sequence_frame_to_ticks(sequence,middle);
            if (!tick || *tick>=target) high=middle;else low=middle+1;
        }
        return low;
    };
    const auto first=lower_bound(range.start),end=lower_bound(range.start+range.duration);
    if (first>=end || end-first>maximum_frames)
        return std::unexpected("The sequence render range has no visible frames or exceeds its frame budget");
    return iiTimelineRender::FrameRange{std::int64_t(first),std::int64_t(end)};
}

void discard_sequence_batch(const std::filesystem::path& root,const SequenceRenderBatch& batch) noexcept {
    if (!root.is_absolute()) return;
    for (const auto& artifact:batch.artifacts) if (safe_token(artifact.token)) {
        try {(void)iiFileProvider::native::File::remove(root/artifact.token);} catch (...) {}
    }
}

std::expected<SequenceRenderBatch,std::string> render_sequence_batch(const SequenceRenderBatchRequest& request) {
    if (!request.private_directory.is_absolute() || !safe_token(request.token_prefix) ||
        !request.maximum_frames || (!request.maximum_new_bytes && !request.plan.frames_to_render.empty()) || request.plan.cancelled ||
        request.plan.frames_to_render.size()>request.maximum_frames)
        return std::unexpected("Invalid sequence render batch or output authority");
    SequenceRenderBatch output;output.plan=request.plan;
    try {
        for (const auto& reused:request.plan.reused) {
            if (request.cancelled && request.cancelled())
                return std::unexpected("The sequence render batch was cancelled");
            const auto found=request.cached_artifacts.find(reused.artifact);
            if (found==request.cached_artifacts.end())
                return std::unexpected("A reused sequence render artifact is not registered");
            const auto checked=read_sequence_artifact(request.private_directory,found->second,
                                                      request.policy.maximum_output_pixels);
            if (!checked) return std::unexpected(checked.error());
        }
        output.frames.reserve(request.plan.frames_to_render.size());
        output.artifacts.reserve(request.plan.frames_to_render.size());
        auto remaining=request.maximum_new_bytes;
        for (const auto frame:request.plan.frames_to_render) {
            if (frame<0 || (request.cancelled && request.cancelled())) {
                discard_sequence_batch(request.private_directory,output);
                return std::unexpected("The sequence render batch was cancelled");
            }
            auto pixels=render_sequence_frame({request.document,request.sequence_id,std::uint64_t(frame),
                                                request.policy,request.cancelled,request.caption_bitmaps});
            if (!pixels) {discard_sequence_batch(request.private_directory,output);return std::unexpected(pixels.error());}
            auto bytes=encode(*pixels,remaining);
            if (!bytes) {discard_sequence_batch(request.private_directory,output);return std::unexpected(bytes.error());}
            const auto token=request.token_prefix+"-"+std::to_string(frame);
            if (!safe_token(token)) {discard_sequence_batch(request.private_directory,output);return std::unexpected("Invalid sequence artifact token");}
            const auto digest=iiFileProvider::native::sha256(*bytes);
            SequenceRenderArtifact artifact{token,digest,std::uint64_t(bytes->size())};
            iiTimelineRender::FrameArtifact indexed{frame,token};
            iiFileProvider::native::File::create(request.private_directory/token,*bytes);
            // All allocations for these records precede publication. The
            // reserved vector slots receive only noexcept string moves.
            output.artifacts.push_back(std::move(artifact));
            output.frames.push_back(std::move(indexed));
            remaining-=bytes->size();
        }
        if (request.cancelled && request.cancelled()) {
            discard_sequence_batch(request.private_directory,output);
            return std::unexpected("The sequence render batch was cancelled");
        }
        return output;
    } catch (const std::exception& error) {
        discard_sequence_batch(request.private_directory,output);
        return std::unexpected(std::string("Cannot render sequence cache: ")+error.what());
    } catch (...) {
        discard_sequence_batch(request.private_directory,output);
        return std::unexpected("Cannot render sequence cache");
    }
}

std::expected<void,std::string> adopt_sequence_batch(SequenceRenderCache& cache,const SequenceRenderBatch& batch,
                                                     std::uint64_t maximum_bytes) {
    try {
        if (batch.artifacts.size()!=batch.frames.size() || cache.stored_bytes>maximum_bytes)
            return std::unexpected("Invalid sequence render cache allowance");
        auto next=cache;
        for (std::size_t i=0;i<batch.artifacts.size();++i) {
            const auto& artifact=batch.artifacts[i];
            if (!safe_token(artifact.token) || artifact.token!=batch.frames[i].artifact || artifact.digest.size()!=64 ||
                artifact.bytes>maximum_bytes-next.stored_bytes ||
                std::ranges::any_of(next.audio_artifacts,[&](const auto& item){return item.file.token==artifact.token;}) ||
                !next.artifacts.emplace(artifact.token,artifact).second)
                return std::unexpected("Invalid or duplicate sequence render artifact");
            next.stored_bytes+=artifact.bytes;
        }
        next.index=iiTimelineRender::complete(cache.index,batch.plan,batch.frames);
        cache=std::move(next);return {};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot publish sequence cache: ")+error.what());
    }
}

// The software preview path has no backend real-time classifier. Treat a
// simple single-source frame as directly playable and request a preview for
// frames that need its CPU effects, transition, interpolation or compositing.
// This is a deterministic capability policy, not a measured playback rate.
bool software_sequence_frame_requires_preview(const SequenceFramePlan& frame) {
    using namespace iiSharedCanvas;
    if (!frame.captions.empty() || !frame.nested_frames.empty() || frame.sources.size()>1) return true;
    const auto active=[](const auto& effects,const auto& times,bool track) {
        return std::ranges::any_of(effects,[&](const auto& effect) {
            const auto selected=sequence_effect_active(effect,times,track);
            // Invalid or incomplete timing is conservatively sent to the
            // compositor, which returns the relevant error to the owner.
            return !selected || *selected;
        });
    };
    for (const auto& source:frame.sources) {
        if (source.transition || !source.match.interpolationPath.empty() || source.path.size()>1) return true;
        for (const auto& stage:source.path)
            if (active(stage.track.effects,stage.effect_times,true) ||
                active(stage.clip.properties.effects,stage.effect_times,false) ||
                stage.track.opacity!=1 || stage.track.blendMode!="normal" ||
                stage.clip.transform!=TimelineTransform{} || stage.clip.crop!=TimelineCrop{}) return true;
    }
    return false;
}

namespace {
// Frame planning validates and walks the project for each candidate. Bound the
// repeated traversal by caller-supplied item authority before entering the
// worker loop, including source sample tables and the main edit collections.
bool sequence_effect_planning_fits(const iiSharedCanvas::Document& document,std::size_t frames,
                                   std::size_t maximum_items) {
    using namespace iiSharedCanvas;
    if (!document.sequenceProject || !maximum_items) return false;
    if (!frames) return true;
    const auto limit=maximum_items/frames;
    if (!limit) return false;
    std::size_t cost=0;
    const auto charge=[&](std::size_t count) {
        if (count>limit-cost) return false;
        cost+=count;return true;
    };
    const auto effects=[&](const auto& values) {
        if (!charge(values.size())) return false;
        for (const auto& effect:values) {
            if (!charge(effect.parameters.size()) || !charge(effect.automation.size()) ||
                !charge(effect.inputIds.size()) || !charge(effect.metadata.size())) return false;
            for (const auto& curve:effect.automation) if (!charge(curve.keyframes.size())) return false;
        }
        return true;
    };
    const auto& project=*document.sequenceProject;
    if (!charge(1) || !charge(project.sequences.size()) || !charge(project.mediaSources.size()) ||
        !charge(project.bins.size()) || !charge(project.renderProfiles.size()) || !charge(project.metadata.size())) return false;
    for (const auto& bin:project.bins)
        if (!charge(bin.mediaSourceIds.size()) || !charge(bin.sequenceIds.size()) || !charge(bin.metadata.size())) return false;
    for (const auto& source:project.mediaSources) {
        if (!charge(source.representations.size()) || !charge(source.metadata.size())) return false;
        for (const auto& representation:source.representations) {
            if (!charge(representation.streams.size()) || !charge(representation.attachments.size()) ||
                !charge(representation.metadata.size())) return false;
            for (const auto& stream:representation.streams)
                if (const auto* video=std::get_if<TimelineVideoStream>(&stream);
                    video && !charge(video->timing.samples.size())) return false;
        }
    }
    for (const auto& sequence:project.sequences) {
        if (!charge(sequence.tracks.size()) || !charge(sequence.linkGroups.size()) ||
            !charge(sequence.markers.size()) || !charge(sequence.metadata.size())) return false;
        for (const auto& link:sequence.linkGroups) if (!charge(link.clipIds.size())) return false;
        for (const auto& track:sequence.tracks) {
            if (track.valueless_by_exception()) return false;
            if (!std::visit([&](const auto& typed) {
                if (!charge(typed.clips.size()) || !charge(typed.transitions.size()) ||
                    !charge(typed.properties.markers.size()) || !charge(typed.properties.metadata.size()) ||
                    !effects(typed.properties.effects)) return false;
                if (typed.properties.effectTimeMap && !charge(typed.properties.effectTimeMap->segments.size())) return false;
                for (const auto& clip:typed.clips)
                    if (!charge(clip.properties.timeMap.size()) || !charge(clip.properties.markers.size()) ||
                        !charge(clip.properties.metadata.size()) || !effects(clip.properties.effects)) return false;
                for (const auto& transition:typed.transitions) {
                    if (!charge(transition.parameters.size()) || !charge(transition.automation.size())) return false;
                    for (const auto& curve:transition.automation) if (!charge(curve.keyframes.size())) return false;
                }
                return true;
            },track)) return false;
        }
    }
    return true;
}
} // namespace

void discard_sequence_batch_group(const std::filesystem::path& root,const SequenceRenderBatchGroup& group) noexcept {
    for (const auto& batch:group.batches) discard_sequence_batch(root,batch);
}

std::expected<SequenceRenderBatchGroup,std::string>
render_sequence_batch_group(const SequenceRenderBatchRequest& request,const iiTimelineRender::Cache& cache,bool effects_only,
                            const SequencePreviewClassifier& classifier) {
    SequenceRenderBatchGroup output{cache.generation,request.plan.request,request.maximum_frames,request.policy.maximum_items,{}};
    try {
        const auto range=request.plan.request.range;
        if (!request.private_directory.is_absolute() || !safe_token(request.token_prefix) || !request.maximum_frames ||
            range.begin<0 || range.end<=range.begin ||
            std::uint64_t(range.end)-std::uint64_t(range.begin)>request.maximum_frames || (effects_only && !classifier) ||
            request.sequence_id!=request.plan.request.profile || request.plan!=iiTimelineRender::plan(cache,request.plan.request) || request.plan.cancelled ||
            request.plan.frames_to_render.size()>request.maximum_frames)
            return std::unexpected("The sequence render plan is stale or exceeds its frame budget");
        if (!effects_only) {
            output.batches.reserve(1);
            auto batch=render_sequence_batch(request);
            if (!batch) return std::unexpected(batch.error());
            output.batches.push_back(std::move(*batch));
            return output;
        }
        // A cache hit is not proof that its file still exists or is intact.
        // Verify borrowed entries before treating them as already rendered.
        for (const auto& reused:request.plan.reused) {
            if (request.cancelled && request.cancelled())
                return std::unexpected("Sequence effects planning was cancelled");
            const auto found=request.cached_artifacts.find(reused.artifact);
            if (found==request.cached_artifacts.end())
                return std::unexpected("A reused sequence render artifact is not registered");
            if (const auto checked=read_sequence_artifact(request.private_directory,found->second,
                    request.policy.maximum_output_pixels);!checked) return std::unexpected(checked.error());
        }
        const auto& frames=request.plan.frames_to_render;
        if (!sequence_effect_planning_fits(request.document,frames.size(),request.policy.maximum_items))
            return std::unexpected("Sequence effects planning exceeds its work budget");
        std::vector<iiTimelineRender::FrameRange> ranges;
        for (const auto frame:frames) {
            if (request.cancelled && request.cancelled())
                return std::unexpected("Sequence effects planning was cancelled");
            if (frame<0) return std::unexpected("A sequence effects frame is invalid");
            auto planned=plan_sequence_frame({request.document,request.sequence_id,std::uint64_t(frame),
                request.policy.maximum_items,request.policy.maximum_matches,request.policy.maximum_media_bytes});
            if (!planned) return std::unexpected(planned.error());
            if (!classifier(*planned)) continue;
            if (!ranges.empty() && ranges.back().end==frame) ++ranges.back().end;
            else ranges.push_back({frame,frame+1});
        }
        // Each interval plan scans cache identities and its own frames. Bound
        // those repeated scans and the later atomic adoption before creating
        // the first artifact, including the entries this batch will add.
        if (ranges.size()>1 && (cache.entries.size()>=request.policy.maximum_items ||
            frames.size()>request.policy.maximum_items-cache.entries.size()-1 ||
            ranges.size()>request.policy.maximum_items/(cache.entries.size()+frames.size()+1)))
            return std::unexpected("Sequence effects cache planning exceeds its work budget");
        output.batches.reserve(ranges.size());
        auto remaining=request.maximum_new_bytes;
        for (const auto range:ranges) {
            auto wanted=request.plan.request;wanted.range=range;
            const auto plan=iiTimelineRender::plan(cache,wanted);
            auto batch=render_sequence_batch({request.document,plan,request.cached_artifacts,request.sequence_id,
                request.token_prefix,request.policy,request.private_directory,remaining,request.maximum_frames,
                request.cancelled,request.caption_bitmaps});
            if (!batch) {discard_sequence_batch_group(request.private_directory,output);return std::unexpected(batch.error());}
            for (const auto& artifact:batch->artifacts) remaining-=artifact.bytes;
            output.batches.push_back(std::move(*batch));
        }
        return output;
    } catch (const std::exception& error) {
        discard_sequence_batch_group(request.private_directory,output);
        return std::unexpected(std::string("Cannot render sequence effects: ")+error.what());
    } catch (...) {
        discard_sequence_batch_group(request.private_directory,output);
        return std::unexpected("Cannot render sequence effects");
    }
}

std::expected<void,std::string> adopt_sequence_batch_group(SequenceRenderCache& cache,
    const SequenceRenderBatchGroup& group,std::uint64_t maximum_bytes) {
    try {
        const auto full=group.request.range;
        if (!group.maximum_frames || !group.maximum_work || full.begin<0 || full.end<=full.begin ||
            std::uint64_t(full.end)-std::uint64_t(full.begin)>group.maximum_frames ||
            group.batches.size()>group.maximum_frames || cache.index.generation!=group.cache_generation)
            return std::unexpected("The sequence render cache changed before publication");
        if (group.batches.empty()) {
            (void)iiTimelineRender::plan(cache.index,group.request);
            return {};
        }
        if (group.batches.size()>1) {
            std::size_t additions=0;
            for (const auto& batch:group.batches) {
                if (batch.frames.size()>group.maximum_work-additions)
                    return std::unexpected("Sequence render group exceeds its work budget");
                additions+=batch.frames.size();
            }
            if (cache.index.entries.size()>=group.maximum_work ||
                additions>group.maximum_work-cache.index.entries.size()-1 ||
                group.batches.size()>group.maximum_work/(cache.index.entries.size()+additions+1))
                return std::unexpected("Sequence render group exceeds its work budget");
        }
        (void)iiTimelineRender::plan(cache.index,group.request);
        auto staged=cache;
        auto end=group.request.range.begin;
        for (const auto& batch:group.batches) {
            const auto range=batch.plan.request.range;
            auto expected=group.request;expected.range=range;
            if (batch.plan.request!=expected || range.begin<end || range.end>group.request.range.end ||
                batch.plan!=iiTimelineRender::plan(cache.index,expected))
                return std::unexpected("The sequence render group contains an invalid or stale interval");
            auto adjusted=batch;
            adjusted.plan=iiTimelineRender::plan(staged.index,expected);
            if (adjusted.plan.frames_to_render!=batch.plan.frames_to_render || adjusted.plan.reused!=batch.plan.reused)
                return std::unexpected("Sequence render intervals overlap or conflict");
            if (auto adopted=adopt_sequence_batch(staged,adjusted,maximum_bytes);!adopted)
                return std::unexpected(adopted.error());
            end=range.end;
        }
        cache=std::move(staged);
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot publish sequence render group: ")+error.what());
    }
}

std::expected<RasterLayer,std::string> read_sequence_artifact(const std::filesystem::path& root,
    const SequenceRenderArtifact& artifact,std::size_t maximum_pixels) {
    if (!root.is_absolute() || !safe_token(artifact.token) || !maximum_pixels || artifact.bytes<12 ||
        maximum_pixels>(std::numeric_limits<std::uint64_t>::max()-12)/4 ||
        artifact.bytes>12+std::uint64_t(maximum_pixels)*4)
        return std::unexpected("Invalid sequence artifact or pixel budget");
    try {
        const auto bytes=iiFileProvider::native::File::read(root/artifact.token,artifact.bytes);
        if (bytes.size()!=artifact.bytes || bytes.substr(0,4)!="CSF1" ||
            iiFileProvider::native::sha256(bytes)!=artifact.digest)
            return std::unexpected("The sequence render artifact changed or is incomplete");
        const auto width=read_u32(bytes,4),height=read_u32(bytes,8);
        if (!width || !height || width>std::uint32_t(std::numeric_limits<int>::max()) ||
            height>std::uint32_t(std::numeric_limits<int>::max()) ||
            std::uint64_t(width)*height>maximum_pixels || 12+std::uint64_t(width)*height*4!=bytes.size())
            return std::unexpected("The sequence render artifact has invalid dimensions");
        auto pixels=makeRasterLayer(int(width),int(height));
        for (std::size_t i=0;i<pixels.pixels.size();++i) pixels.pixels[i]=read_u32(bytes,12+i*4);
        return pixels;
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot read sequence render artifact: ")+error.what());
    }
}

std::expected<std::size_t,std::string> invalidate_sequence_cache(SequenceRenderCache& cache,
    const std::filesystem::path& root,const iiTimelineRender::InvalidationRequest& request) {
    if (!root.is_absolute()) return std::unexpected("The sequence render cache directory is invalid");
    try {
        auto next=iiTimelineRender::invalidate(cache.index,request);
        for (const auto& token:next.discard) if (!safe_token(token) || !cache.artifacts.contains(token))
            return std::unexpected("The sequence render cache registry is inconsistent");
        std::unordered_set<std::string> live;
        live.reserve(next.cache.entries.size());
        for (const auto& entry:next.cache.entries) live.insert(entry.artifact);
        std::vector<std::string> disposable;
        disposable.reserve(cache.artifacts.size());
        for (const auto& [token,artifact]:cache.artifacts)
            if (!live.contains(token)) disposable.push_back(token);
        cache.index=std::move(next.cache);
        std::size_t removed=0;bool failed=false;
        for (const auto& token:disposable) {
            auto found=cache.artifacts.find(token);
            try {
                (void)iiFileProvider::native::File::remove(root/token);
                cache.stored_bytes-=found->second.bytes;cache.artifacts.erase(found);++removed;
            } catch (...) {failed=true;}
        }
        for (auto item=cache.audio_artifacts.begin();item!=cache.audio_artifacts.end();) {
            const bool matches=item->document==request.document && (!request.revision || item->revision==*request.revision) &&
                (!request.profile || item->sequence==*request.profile) &&
                (!request.range || (item->frames.begin<request.range->end && request.range->begin<item->frames.end));
            if (!matches) {++item;continue;}
            if (!safe_token(item->file.token) || item->file.bytes>cache.stored_bytes)
                return std::unexpected("The sequence audio cache registry is inconsistent");
            try {
                (void)iiFileProvider::native::File::remove(root/item->file.token);
                cache.stored_bytes-=item->file.bytes;item=cache.audio_artifacts.erase(item);++removed;
            } catch (...) {failed=true;++item;}
        }
        if (failed) return std::unexpected("Some sequence render files could not be removed");
        return removed;
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot invalidate sequence render cache: ")+error.what());
    }
}
} // namespace congregation::native

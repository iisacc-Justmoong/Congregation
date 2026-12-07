#include <Application/SequenceRenderCache.h>
#include <Canvas/Artwork.h>
#include <Timeline/SequenceFrameComposite.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// A detached caption-only sequence yields two nonadjacent intervals requiring
// composition, with plain empty frames between them. No user media is read.
Document fixture() {
    Document document;document.extent={2,2};
    document.assets.emplace_back(RasterAsset{"art",makeRasterLayer(2,2,0xff123456U)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"art"}});
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};
    sequence.editingFrameRate={24,1};sequence.durationTicks=10;sequence.workArea=TimelineTickRange{0,10};
    sequence.canvasExtent={2,2};
    TimelineSubtitleTrack track;track.properties.id="captions";
    for (const auto& [id,start]:std::array{std::pair{"first",1},std::pair{"second",6}}) {
        TimelineSubtitleClip caption;caption.properties.id=id;caption.text=id;
        caption.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,{1,24},{}};
        caption.properties.timelineRange={start,2};caption.properties.sourceRange={0,2};
        track.clips.push_back(std::move(caption));
    }
    sequence.tracks.emplace_back(std::move(track));project.sequences.push_back(std::move(sequence));
    document.sequenceProject=std::move(project);return document;
}

// The independently supplied rasters represent the native UI's text output;
// the compositor borrows them and the test verifies their ownership is retained.
std::vector<SequenceCaptionBitmap> captions() {
    return {{"captions","first",0,0,std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xffff0000U}})},
            {"captions","second",1,1,std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xff0000ffU}})}};
}

TimelineEffect invert_effect() {
    TimelineEffect effect;effect.id="invert";effect.pluginId="iiGraphicAdjust.invert";return effect;
}

// A document-owned raw sequence provides real frame matching and decoding;
// only the middle clip has a CPU effect. The surrounding clips are plain.
Document video_fixture() {
    auto document=fixture();
    auto& project=*document.sequenceProject;
    auto& sequence=project.sequences.front();sequence.tracks.clear();
    std::vector<std::uint8_t> bytes{'I','I','S','A','R','G','B','1'};
    const auto put32=[&](std::uint32_t value) {
        for (unsigned n=0;n<4;++n) bytes.push_back(std::uint8_t(value>>(n*8)));
    };
    put32(2);put32(2);put32(10);put32(0);
    for (int i=0;i<40;++i) put32(0xff000000U);
    TimelineVideoStream stream;stream.id="stream";stream.timeBase={1,24};stream.durationTicks=10;
    stream.codec.identifier="iisacc.raw-argb32";stream.codedExtent=stream.displayExtent={2,2};
    stream.timing.nominal=TimelineFrameRate{24,1};stream.pixelFormat="argb32";stream.bitDepth=8;
    stream.alphaMode=TimelineAlphaMode::Straight;stream.frameCount=10;
    TimelineMediaRepresentation representation;representation.id="representation";representation.ownedMediaId="media";
    representation.timeBase={1,24};representation.durationTicks=10;
    representation.container.identifier="iisacc.raw-argb32-sequence";
    representation.container.mimeType="application/vnd.iisacc.argb32-sequence";
    representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource media;media.id="source";
    media.originalRepresentationId=media.activeRepresentationId="representation";
    media.representations.push_back(std::move(representation));project.mediaSources.push_back(std::move(media));
    document.sequenceMedia.push_back({"media","application/vnd.iisacc.argb32-sequence",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});
    TimelineVideoTrack track;track.properties.id="video";
    for (const auto& [id,start,duration]:std::array{
            std::tuple{"plain-a",0,3},std::tuple{"effect",3,2},std::tuple{"plain-b",5,5}}) {
        TimelineVideoClip clip;clip.properties.id=id;clip.properties.source=TimelineMediaReference{"source","stream"};
        clip.properties.timelineRange={start,duration};clip.properties.sourceRange={start,duration};
        if (start==3) clip.properties.effects.push_back(invert_effect());
        track.clips.push_back(std::move(clip));
    }
    sequence.tracks.emplace_back(std::move(track));return document;
}

// A track effect must be evaluated after the clip's positioning and before
// track opacity and blending, without touching the backdrop or source images.
void track_effects() {
    SequenceFramePlan plan;plan.sequence_id="sequence";plan.extent={2,1};
    plan.sequences.push_back({"sequence",{2,1},{"bottom","top"}});
    SequenceFrameStage bottom;bottom.sequence_id="sequence";bottom.track_id="bottom";
    bottom.track.id="bottom";bottom.clip.properties.id="bottom-clip";
    SequenceFrameStage top;top.sequence_id="sequence";top.track_id="top";
    top.track.id="top";top.track.opacity=.5;top.track.effects.push_back(invert_effect());
    top.clip.properties.id="top-clip";top.clip.transform.position.x=1;
    SequenceFrameSource first;first.path={bottom};SequenceFrameSource second;second.path={top};
    plan.sources={first,second};
    const std::vector<std::shared_ptr<const RasterLayer>> sources{
        std::make_shared<const RasterLayer>(RasterLayer{2,1,{0xff000000U,0xff000000U}}),
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xff000000U}})};
    const auto compose=[&](std::size_t pixels=2048) {
        return composite_sequence_frame({plan,sources,SequenceTrackOrder::first_is_bottom,
            SequenceCropUnits::pixels,SequenceSkewUnits::factor,2,pixels,256,{},{}});
    };
    const auto result=compose();
    require(result && result->pixels[0]==0xff000000U &&
            std::abs(int((result->pixels[1]>>16)&255)-128)<=1 &&
            std::abs(int((result->pixels[1]>>8)&255)-128)<=1 &&
            std::abs(int(result->pixels[1]&255)-128)<=1,
            "Track effect did not preserve positioning, background and track opacity");
    require(sources[1]->pixels[0]==0xff000000U && !compose(4),
            "A track effect changed its borrowed source or exceeded its pixel budget");
    auto& effect=plan.sources[1].path[0].track.effects[0];effect.bypass=true;
    require(compose() && compose()->pixels[1]==0xff000000U,"A bypassed track effect was applied");
    effect.bypass=false;effect.pluginId="unsupported.effect";
    require(!compose(),"An unsupported track effect was silently ignored");
    effect=invert_effect();plan.sources[1].path[0].track.effectTimeMap=TimelineTrackEffectTimeMap{};
    require(!compose(),"A mapped track effect was evaluated without its time mapping");

    SequenceFramePlan transition;transition.sequence_id="sequence";transition.extent={1,1};
    transition.sequences.push_back({"sequence",{1,1},{"video"}});
    SequenceFrameStage outgoing;outgoing.sequence_id="sequence";outgoing.track_id="video";
    outgoing.track.id="video";outgoing.track.effects.push_back(invert_effect());
    outgoing.clip.properties.id="out";
    auto incoming=outgoing;incoming.clip.properties.id="in";
    SequenceFrameSource a;a.path={outgoing};a.transition=SequenceFrameTransition{"cut",.25,false};
    SequenceFrameSource b;b.path={incoming};b.transition=SequenceFrameTransition{"cut",.25,true};
    transition.sources={a,b};
    const std::vector<std::shared_ptr<const RasterLayer>> transition_sources{
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xff000000U}}),
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xffffffffU}})};
    const auto mixed=composite_sequence_frame({transition,transition_sources,SequenceTrackOrder::first_is_bottom,
        SequenceCropUnits::pixels,SequenceSkewUnits::factor,1,2048,256,{},{}});
    require(mixed && std::abs(int(mixed->pixels[0]&255)-191)<=1,
            "Track effect was not applied once after the transition");
}

// The software classifier can be replaced by a host-provided capability
// policy; its own decisions depend only on the detached frame plan.
void classifier_contract() {
    SequenceFramePlan frame;
    require(!software_sequence_frame_requires_preview(frame),"An empty frame required an effect preview");
    SequenceFrameSource source;source.path.emplace_back();frame.sources.push_back(source);
    require(!software_sequence_frame_requires_preview(frame),"A plain source required an effect preview");
    frame.sources[0].path[0].clip.properties.effects.push_back(invert_effect());
    require(software_sequence_frame_requires_preview(frame),"An active effect was omitted");
    frame.sources[0].path[0].clip.properties.effects[0].bypass=true;
    require(!software_sequence_frame_requires_preview(frame),"A bypassed effect was classified as active");
    frame.sources[0].transition=SequenceFrameTransition{"transition",.5,false};
    require(software_sequence_frame_requires_preview(frame),"A transition was omitted");
}

void cache_contract(const std::filesystem::path& root,const SequenceRenderPolicy& policy) {
    const auto document=fixture();const auto images=captions();
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid effects fixture");
    SequenceRenderCache cache;
    const iiTimelineRender::RenderRequest wanted{"job","document","1","sequence",{0,10},std::nullopt,std::nullopt};
    const auto run=[&](const iiTimelineRender::RenderPlan& plan,const auto& bitmaps,bool effects,
                       const std::function<bool()>& cancelled=std::function<bool()>{}) {
        return render_sequence_batch_group({document,plan,cache.artifacts,"sequence","effects",policy,root,
            policy.maximum_cached_bytes,policy.maximum_render_batch_frames,cancelled,bitmaps},cache.index,effects,
            software_sequence_frame_requires_preview);
    };
    const auto plan=iiTimelineRender::plan(cache.index,wanted);
    auto oversized=plan;oversized.request.range.end=std::numeric_limits<std::int64_t>::max();
    require(!run(oversized,images,true),"An unbounded render request was planned");
    const std::vector<SequenceCaptionBitmap> missing{images.front()};
    require(!run(plan,missing,true) && std::ranges::all_of(std::filesystem::directory_iterator(root),[](const auto& item) {
                return item.path().filename()==".iisacc-temporary.lock";
            }),
            "A later failed interval left partial preview artifacts");
    const auto output=run(plan,images,true);
    require(output && output->batches.size()==2 && output->batches[0].plan.request.range==iiTimelineRender::FrameRange{1,3} &&
            output->batches[1].plan.request.range==iiTimelineRender::FrameRange{6,8} && cache.index.entries.empty(),
            "Effects-only rendering did not select disjoint uncached intervals");
    require(adopt_sequence_batch_group(cache,*output,policy.maximum_cached_bytes) && cache.index.entries.size()==4,
            "Effects-only intervals were not atomically published");
    require(std::ranges::none_of(cache.index.entries,[](const auto& entry){return entry.frame==4;}),
            "A plain gap was rendered by the effects-only action");
    const auto cached=cache.index;
    const auto no_work=run(iiTimelineRender::plan(cache.index,wanted),images,true);
    require(no_work && no_work->batches.empty() && adopt_sequence_batch_group(cache,*no_work,policy.maximum_cached_bytes) &&
            cache.index==cached,"A fully rendered effects selection changed the cache");
    require(!run(iiTimelineRender::plan(cache.index,wanted),images,true,std::function<bool()>{[]{return true;}}) &&
            cache.index==cached,"Cancellation changed the cache");
    auto custom=wanted;custom.range={3,6};
    const auto custom_plan=iiTimelineRender::plan(cache.index,custom);
    const auto selected=render_sequence_batch_group({document,custom_plan,cache.artifacts,"sequence","custom",policy,root,
        policy.maximum_cached_bytes,policy.maximum_render_batch_frames,{},images},cache.index,true,
        [](const SequenceFramePlan&){return true;});
    require(selected && selected->batches.size()==1 && selected->batches[0].frames.size()==3,
            "The explicitly injected preview classifier was ignored");
    auto stale=cache;++stale.index.generation;
    const auto stale_before=stale.index;
    require(!adopt_sequence_batch_group(stale,*selected,policy.maximum_cached_bytes) && stale.index==stale_before,
            "A stale cache accepted a partial render group");
    discard_sequence_batch_group(root,*selected);
    const auto all=run(iiTimelineRender::plan(cache.index,wanted),images,false);
    require(all && adopt_sequence_batch_group(cache,*all,policy.maximum_cached_bytes) && cache.index.entries.size()==10,
            "Full-range rendering did not retain existing effects and fill remaining frames");
    const auto entry=std::ranges::find_if(cache.index.entries,[](const auto& item){return item.frame==1;});
    require(entry!=cache.index.entries.end(),"The rendered caption frame is missing");
    const auto artifact=cache.artifacts.find(entry->artifact);
    require(artifact!=cache.artifacts.end(),"The rendered artifact is missing");
    const auto pixels=read_sequence_artifact(root,artifact->second,4);
    require(pixels && pixels->pixels[0]==0xffff0000U,"The cached caption pixels changed");

    const auto before=cache.index;
    {std::ofstream corrupt(root/artifact->second.token,std::ios::binary|std::ios::trunc);corrupt<<"broken";}
    require(!run(iiTimelineRender::plan(cache.index,wanted),images,true) && cache.index==before,
            "A corrupted reused preview was accepted or changed the cache");
}

void video_cache_contract(const std::filesystem::path& root,const SequenceRenderPolicy& policy) {
    const auto document=video_fixture();
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid owned-video effects fixture");
    SequenceRenderCache cache;
    const auto plan=iiTimelineRender::plan(cache.index,{"video-job","video-document","1","sequence",{0,10},
                                                        std::nullopt,std::nullopt});
    const std::vector<SequenceCaptionBitmap> no_captions;
    const auto output=render_sequence_batch_group({document,plan,cache.artifacts,"sequence","video",policy,root,
        policy.maximum_cached_bytes,policy.maximum_render_batch_frames,{},no_captions},cache.index,true,
        software_sequence_frame_requires_preview);
    require(output && output->batches.size()==1 &&
            output->batches[0].plan.request.range==iiTimelineRender::FrameRange{3,5} &&
            adopt_sequence_batch_group(cache,*output,policy.maximum_cached_bytes) && cache.index.entries.size()==2,
            "Effects-only rendering did not select only the filtered video clip");
    const auto artifact=cache.artifacts.find(cache.index.entries.front().artifact);
    require(artifact!=cache.artifacts.end(),"A filtered video artifact is missing");
    const auto pixels=read_sequence_artifact(root,artifact->second,4);
    require(pixels && pixels->pixels[0]==0xffffffffU,"The selected video effect did not reach the preview");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(fixture()) && artwork.save(std::filesystem::path{argv[3]}),"Cannot save effects fixture");
        return 0;
    }
    require(argc==3,"Resource directory and render policy are required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(),"Cannot allocate effects test resources");
    const auto bytes=iiFileProvider::native::File::read(argv[2],64U*1024U);
    const auto policy=parse_sequence_render_policy(bytes);require(bool(policy),"Cannot read render policy");
    classifier_contract();track_effects();cache_contract(temporary.path(),*policy);
    video_cache_contract(temporary.path(),*policy);
    std::cout<<"SEQUENCE_EFFECTS_RENDER_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

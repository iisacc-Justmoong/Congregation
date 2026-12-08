#include <Application/SequenceRenderCache.h>
#include <Application/SequenceRenderJob.h>
#include <Canvas/Artwork.h>
#include <Timeline/SequenceFramePlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// Constant video frames make effect timing observable independently of media
// sampling. The only bright pixel also makes Gaussian blur strengths distinct.
Document fixture() {
    Document document;document.extent={5,5};
    document.assets.emplace_back(RasterAsset{"art",makeRasterLayer(5,5,0xff000000U)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"art"}});
    std::vector<std::uint8_t> bytes{'I','I','S','A','R','G','B','1'};
    const auto put=[&](std::uint32_t value) {for (unsigned i=0;i<4;++i) bytes.push_back(std::uint8_t(value>>(8*i)));};
    put(5);put(5);put(32);put(0);
    for (int frame=0;frame<32;++frame) for (int pixel=0;pixel<25;++pixel)
        put(pixel==12 ? 0xffffffffU : 0xff000000U);
    TimelineVideoStream stream;stream.id="stream";stream.timeBase={1,24};stream.durationTicks=32;
    stream.codec.identifier="iisacc.raw-argb32";stream.codedExtent=stream.displayExtent={5,5};
    stream.timing.nominal=TimelineFrameRate{24,1};stream.pixelFormat="argb32";stream.bitDepth=8;
    stream.alphaMode=TimelineAlphaMode::Straight;stream.frameCount=32;
    TimelineMediaRepresentation representation;representation.id="representation";representation.ownedMediaId="media";
    representation.timeBase={1,24};representation.durationTicks=32;
    representation.container.identifier="iisacc.raw-argb32-sequence";
    representation.container.mimeType="application/vnd.iisacc.argb32-sequence";
    representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource media;media.id="source";
    media.originalRepresentationId=media.activeRepresentationId="representation";
    media.representations.push_back(std::move(representation));
    TimelineVideoClip clip;clip.properties.id="clip";clip.properties.source=TimelineMediaReference{"source","stream"};
    clip.properties.timelineRange={0,16};clip.properties.sourceRange={0,16};
    TimelineVideoTrack track;track.properties.id="video";track.clips.push_back(std::move(clip));
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};sequence.editingFrameRate={24,1};
    sequence.durationTicks=16;sequence.workArea=TimelineTickRange{0,16};sequence.canvasExtent={5,5};
    sequence.tracks.emplace_back(std::move(track));
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    project.mediaSources.push_back(std::move(media));project.sequences.push_back(std::move(sequence));
    document.sequenceProject=std::move(project);
    document.sequenceMedia.push_back({"media","application/vnd.iisacc.argb32-sequence",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});
    return document;
}

TimelineVideoTrack& track(Document& document) {
    return std::get<TimelineVideoTrack>(document.sequenceProject->sequences.back().tracks.front());
}
TimelineEffect invert(std::string id,TimelineTickRange range) {
    TimelineEffect effect;effect.id=std::move(id);effect.pluginId="iiGraphicAdjust.invert";effect.activeRange=range;
    return effect;
}
TimelineEffect blur(double sigma) {
    TimelineEffect effect;effect.id="blur";effect.pluginId="iiGraphicAdjust.gaussian_blur";
    effect.parameters.push_back({"sigma",sigma});return effect;
}
TimelineAutomationCurve curve(TimelineKeyframeInterpolation interpolation) {
    TimelineAutomationCurve value;value.parameterId="sigma";value.defaultValue=1.;
    value.keyframes={{2,0.,interpolation,{},{}},{6,4.,TimelineKeyframeInterpolation::Linear,{},{}},
                     {10,0.,TimelineKeyframeInterpolation::Linear,{},{}}};
    return value;
}
RasterLayer render(const Document& document,std::uint64_t frame,const SequenceRenderPolicy& policy,
                   std::string sequence="sequence") {
    auto result=render_sequence_frame({document,std::move(sequence),frame,policy,{},{}});
    if (!result) {
        const auto validation=validateTimelineProject(*document.sequenceProject);
        if (!validation.ok())
            throw std::runtime_error(result.error()+": "+validation.issues.front().path+": "+validation.issues.front().message);
        throw std::runtime_error(result.error());
    }
    return std::move(*result);
}
SequenceFramePlan plan(const Document& document,std::uint64_t frame,std::string sequence="sequence") {
    auto result=plan_sequence_frame({document,std::move(sequence),frame,4096,128,1024*1024});
    if (!result) throw std::runtime_error(result.error());
    return std::move(*result);
}

void ranges_and_content(const SequenceRenderPolicy& policy) {
    auto document=fixture();track(document).clips[0].properties.effects.push_back(invert("range",{4,4}));
    const auto original=document.sequenceProject;
    for (const auto& [frame,expected]:std::array{std::pair{3U,false},std::pair{4U,true},
                                                 std::pair{7U,true},std::pair{8U,false}}) {
        require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid ranged effect fixture");
        const auto current=plan(document,frame);
        require(software_sequence_frame_requires_preview(current)==expected,"Effect preview ignored its half-open range");
        require(render(document,frame,policy).pixels[0]==(expected ? 0xffffffffU : 0xff000000U),
                "Clip effect range changed the wrong frame");
    }
    require(document.sequenceProject==original,"Ranged effect rendering mutated its project");
    auto& clip=track(document).clips[0];clip.properties.contentWindow=TimelineClipContentWindow{4,20};
    clip.properties.sourceRange.duration=20;
    clip.properties.effects[0].activeRange=TimelineTickRange{4,2};
    require(render(document,0,policy).pixels[0]==0xffffffffU && render(document,1,policy).pixels[0]==0xffffffffU &&
            render(document,2,policy).pixels[0]==0xff000000U,"Trimmed clip lost its original effect coordinates");
    auto unknown=invert("unknown",{8,1});unknown.pluginId="unsupported.effect";
    clip.properties.effects.push_back(std::move(unknown));
    require(render(document,3,policy).pixels[0]==0xff000000U,"Inactive unknown effect blocked a frame");
    require(!render_sequence_frame({document,"sequence",4,policy,{},{}}),"Active unknown effect was silently skipped");
}

void automation(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto effect=blur(0.);effect.automation.push_back(curve(TimelineKeyframeInterpolation::Linear));
    track(document).clips[0].properties.effects.push_back(effect);
    const auto original=document.sequenceProject;
    const auto expected=[&](std::uint64_t frame,double sigma) {
        auto copy=document;auto& item=track(copy).clips[0].properties.effects[0];
        item.automation.clear();item.parameters[0].value=sigma;
        return render(copy,frame,policy).pixels;
    };
    require(render(document,0,policy).pixels==expected(0,0.) &&
            render(document,4,policy).pixels==expected(4,2.) &&
            render(document,8,policy).pixels==expected(8,2.) &&
            render(document,12,policy).pixels==expected(12,0.),"Linear automation or endpoint hold is incorrect");
    auto& animated=track(document).clips[0].properties.effects[0];
    animated.automation[0].keyframes[0].interpolation=TimelineKeyframeInterpolation::Hold;
    require(render(document,4,policy).pixels==expected(4,0.),"Hold automation interpolated between values");
    animated.automation[0].keyframes[0].interpolation=TimelineKeyframeInterpolation::Bezier;
    animated.automation[0].keyframes[0].outgoing={4./3.,4.};
    animated.automation[0].keyframes[1].incoming={-4./3.,0.};
    require(render(document,4,policy).pixels==expected(4,3.5),"Bezier automation used the wrong curve or time");
    animated.automation[0].keyframes[0].outgoing.timeOffset=-1.;
    require(!render_sequence_frame({document,"sequence",4,policy,{},{}}),"Non-monotone Bezier time was accepted");
    animated.automation[0].keyframes.clear();animated.automation[0].defaultValue=3.;
    require(render(document,4,policy).pixels==expected(4,3.),"Empty automation did not use its default value");
    require(document.sequenceProject!=original,"Automation fixture did not exercise modified snapshots");
}

void mapped_track(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto& video=track(document);
    video.properties.effectTimeMap=TimelineTrackEffectTimeMap{24,{{{0,4},0},{{4,6},10}}};
    video.properties.effects.push_back(invert("mapped",{10,3}));
    for (const auto& [frame,expected]:std::array{std::pair{3U,false},std::pair{4U,true},
            std::pair{6U,true},std::pair{7U,false},std::pair{10U,false}}) {
        require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid mapped effect fixture");
        require(software_sequence_frame_requires_preview(plan(document,frame))==expected,
                "Mapped track effect preview selected the wrong frame");
        require(render(document,frame,policy).pixels[0]==(expected ? 0xffffffffU : 0xff000000U),
                "Mapped track effect used the output time or applied inside a gap");
    }
    auto mapped=blur(0.);TimelineAutomationCurve keys;keys.parameterId="sigma";keys.defaultValue=0.;
    keys.keyframes={{0,0.},{12,3.},{24,0.}};mapped.automation.push_back(std::move(keys));
    video.properties.effects={std::move(mapped)};
    auto constant=document;auto& reference=track(constant).properties.effects[0];
    reference.automation.clear();reference.parameters[0].value=2.5;
    require(render(document,4,policy).pixels==render(constant,4,policy).pixels,
            "Track automation ignored its mapped source time");
}

void exact_origins_and_fraction(const SequenceRenderPolicy& policy) {
    for (const std::int64_t start:{std::int64_t(9007199254741001LL),std::int64_t(-9007199254741001LL)}) {
        auto document=fixture();auto& sequence=document.sequenceProject->sequences[0];
        sequence.startTicks=start;sequence.workArea=TimelineTickRange{start,16};
        auto& clip=track(document).clips[0];clip.properties.timelineRange.start=start;
        clip.properties.effects.push_back(invert("large-origin",{4,1}));
        require(render(document,3,policy).pixels[0]==0xff000000U &&
                render(document,4,policy).pixels[0]==0xffffffffU &&
                render(document,5,policy).pixels[0]==0xff000000U,
                "A large signed sequence origin changed effect boundaries");
    }
    auto document=fixture();document.sequenceProject->sequences[0].timeBase={1,12};
    track(document).clips[0].properties.sourceRange.duration=32;
    track(document).clips[0].properties.effects.push_back(invert("fraction",{1,1}));
    const auto middle=plan(document,3);
    const auto time=middle.sources.front().path.front().effect_times->clip;
    require(time.whole==1 && time.remainder==1 && time.denominator==2 &&
            render(document,1,policy).pixels[0]==0xff000000U &&
            render(document,3,policy).pixels[0]==0xffffffffU &&
            render(document,4,policy).pixels[0]==0xff000000U,
            "Fractional frame time or half-open effect boundary was rounded");
}

void nested_blend(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto& child=track(document).clips[0];
    child.properties.effects.push_back(invert("child-effect",{0,1}));
    TimelineVideoClip parent;parent.properties.id="parent-clip";
    parent.properties.source=TimelineSequenceReference{"sequence",TimelineStreamKind::Video};
    parent.properties.timelineRange={0,32};parent.properties.sourceRange={0,16};
    parent.properties.playbackRate={1,2};parent.properties.videoSampling=TimelineVideoSampling::Blend;
    parent.properties.effects.push_back(invert("parent-effect",{0,1}));
    TimelineVideoTrack parent_track;parent_track.properties.id="parent-track";parent_track.clips.push_back(parent);
    TimelineSequence root;root.id="root";root.timeBase={1,24};root.editingFrameRate={24,1};
    root.durationTicks=32;root.workArea=TimelineTickRange{0,32};root.canvasExtent={5,5};
    root.tracks.emplace_back(std::move(parent_track));
    document.sequenceProject->sequences.insert(document.sequenceProject->sequences.begin(),std::move(root));
    document.sequenceProject->activeSequenceId="root";
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested timed-effects fixture");
    require(render(document,0,policy,"root").pixels[0]==0xff000000U,
            "Parent effect did not run after the child effect");
    const auto image=render(document,1,policy,"root");
    require(std::abs(int(image.pixels[0]&255)-128)<=1,
            "Nested frame branches did not evaluate child effects at their own times");
    const auto current=plan(document,1,"root");
    require(current.sources.size()==2 && current.sources[0].path.size()==2 && current.sources[1].path.size()==2 &&
            current.sources[0].path[1].effect_times->clip.whole==0 &&
            current.sources[1].path[1].effect_times->clip.whole==1,
            "Nested frame branches lost their distinct effect times");
}

void transition_handles(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto& video=track(document);
    auto outgoing=video.clips[0];outgoing.properties.id="outgoing";
    outgoing.properties.timelineRange={0,8};outgoing.properties.sourceRange={0,8};
    outgoing.properties.effects.push_back(invert("outgoing-effect",{7,1}));
    auto incoming=outgoing;incoming.properties.id="incoming";
    incoming.properties.timelineRange={8,8};incoming.properties.sourceRange={8,8};
    incoming.properties.effects={invert("incoming-effect",{0,1})};
    video.clips={std::move(outgoing),std::move(incoming)};
    TimelineTransition transition;transition.id="cross";transition.typeId="builtin.cross-dissolve";
    transition.fromClipId="outgoing";transition.toClipId="incoming";transition.timelineRange={7,2};
    transition.alignment=TimelineTransitionAlignment::CenteredOnCut;video.transitions.push_back(transition);
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid transition timed-effects fixture");
    const auto before=plan(document,7);
    require(before.sources.size()==2 && before.sources[1].path[0].effect_times->clip.whole==-1 &&
            render(document,7,policy).pixels[0]==0xffffffffU,
            "The incoming transition handle did not retain its negative clip time");
    const auto at_cut=render(document,8,policy).pixels[0];
    require(std::abs(int(at_cut&255)-128)<=1,"Transition effects used the wrong endpoint times");
}

void failures(const SequenceRenderPolicy& policy) {
    auto document=fixture();track(document).clips[0].properties.effects.push_back(invert("range",{0,2}));
    const auto original=document.sequenceProject;
    require(!render_sequence_frame({document,"sequence",0,policy,[]{return true;},{}}),
            "Cancelled effect rendering returned pixels");
    auto restricted=policy;restricted.maximum_items=1;restricted.maximum_matches=1;
    require(!render_sequence_frame({document,"sequence",0,restricted,{},{}}),
            "An exhausted effect work budget was ignored");
    require(document.sequenceProject==original,"A failed effect render mutated its project");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        auto document=fixture();track(document).clips[0].properties.effects.push_back(invert("range",{4,4}));
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(document) && artwork.save(std::filesystem::path{argv[3]}),"Cannot save timed-effects fixture");
        return 0;
    }
    require(argc==2,"Render policy path is required");
    const auto bytes=iiFileProvider::native::File::read(argv[1],64U*1024U);
    const auto policy=parse_sequence_render_policy(bytes);require(bool(policy),"Cannot read render policy");
    ranges_and_content(*policy);automation(*policy);mapped_track(*policy);
    exact_origins_and_fraction(*policy);nested_blend(*policy);transition_handles(*policy);failures(*policy);
    std::cout<<"SEQUENCE_TIMED_EFFECTS_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

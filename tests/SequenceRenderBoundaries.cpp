#include <Application/SequenceAudioRender.h>
#include <Application/SequenceRenderJob.h>
#include <Timeline/SequenceFramePlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// Each source owns ten solid-color raw frames. Separate media makes the
// transition's outgoing, halfway and post-transition results observable.
void add_video(Document& document,const std::string& id,std::uint32_t color) {
    auto& project=*document.sequenceProject;
    std::vector<std::uint8_t> bytes{'I','I','S','A','R','G','B','1'};
    const auto put32=[&](std::uint32_t value) {
        for (unsigned n=0;n<4;++n) bytes.push_back(std::uint8_t(value>>(n*8)));
    };
    put32(2);put32(2);put32(10);put32(0);
    for (int i=0;i<40;++i) put32(color);
    TimelineVideoStream stream;stream.id=id+"-stream";stream.timeBase={1,24};stream.durationTicks=10;
    stream.codec.identifier="iisacc.raw-argb32";stream.codedExtent=stream.displayExtent={2,2};
    stream.timing.nominal=TimelineFrameRate{24,1};stream.pixelFormat="argb32";stream.bitDepth=8;
    stream.alphaMode=TimelineAlphaMode::Straight;stream.frameCount=10;
    TimelineMediaRepresentation representation;representation.id=id+"-representation";
    representation.ownedMediaId=id+"-media";representation.timeBase={1,24};representation.durationTicks=10;
    representation.container.identifier="iisacc.raw-argb32-sequence";
    representation.container.mimeType="application/vnd.iisacc.argb32-sequence";
    representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource source;source.id=id;source.originalRepresentationId=source.activeRepresentationId=representation.id;
    source.representations.push_back(std::move(representation));project.mediaSources.push_back(std::move(source));
    document.sequenceMedia.push_back({id+"-media","application/vnd.iisacc.argb32-sequence",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});
}

Document transition_fixture() {
    Document document;document.extent={2,2};
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};sequence.editingFrameRate={24,1};
    sequence.durationTicks=10;sequence.canvasExtent={2,2};
    TimelineVideoTrack track;track.properties.id="video";
    TimelineVideoClip outgoing;outgoing.properties.id="outgoing";
    outgoing.properties.source=TimelineMediaReference{"red","red-stream"};
    outgoing.properties.timelineRange={0,5};outgoing.properties.sourceRange={0,5};
    TimelineVideoClip incoming;incoming.properties.id="incoming";
    incoming.properties.source=TimelineMediaReference{"blue","blue-stream"};
    incoming.properties.timelineRange={5,5};incoming.properties.sourceRange={5,5};
    track.clips={std::move(outgoing),std::move(incoming)};
    TimelineTransition transition;transition.id="dissolve";transition.typeId="builtin.cross-dissolve";
    transition.fromClipId="outgoing";transition.toClipId="incoming";transition.timelineRange={4,2};
    transition.alignment=TimelineTransitionAlignment::CenteredOnCut;track.transitions.push_back(std::move(transition));
    sequence.tracks.emplace_back(std::move(track));project.sequences.push_back(std::move(sequence));
    document.sequenceProject=std::move(project);add_video(document,"red",0xffff0000U);add_video(document,"blue",0xff0000ffU);
    return document;
}

// The generated clip is deliberately unsupported while active. Before its
// start and at its exclusive end it must not suppress the surrounding frame.
void generated_boundaries(std::int64_t start,TimelineTimeBase base,TimelineFrameRate rate,
                          std::int64_t clip_start,std::int64_t duration,std::uint64_t active,
                          std::uint64_t after) {
    Document document;document.extent={2,2};
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase=base;sequence.editingFrameRate=rate;
    sequence.startTicks=start;sequence.durationTicks=100;sequence.canvasExtent={2,2};
    TimelineVideoTrack track;track.properties.id="track";TimelineVideoClip clip;clip.properties.id="generated";
    clip.properties.source=TimelineGeneratedReference{"generator",TimelineStreamKind::Video,base,{}};
    clip.properties.timelineRange={clip_start,duration};clip.properties.sourceRange={0,duration};
    track.clips.push_back(std::move(clip));sequence.tracks.emplace_back(std::move(track));
    project.sequences.push_back(std::move(sequence));document.sequenceProject=std::move(project);
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid generated boundary fixture");
    const auto plan=[&](std::uint64_t frame){return plan_sequence_frame({document,"sequence",frame,256,64,4096});};
    const auto before=plan(0);
    if (!before) throw std::runtime_error("A future generated clip blocked an earlier frame: "+before.error());
    require(!plan(active),"An active generated clip was silently omitted");
    const auto ended=plan(after);
    if (!ended) throw std::runtime_error("An ended generated clip blocked the following frame: "+ended.error());
}

void frame_boundaries(const SequenceRenderPolicy& policy) {
    auto document=transition_fixture();const auto original=document.sequenceProject;
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid transition boundary fixture");
    const auto frame=[&](std::uint64_t index) {
        auto result=render_sequence_frame({document,"sequence",index,policy,{},{}});
        if (!result) throw std::runtime_error(result.error());
        return result->pixels.front();
    };
    require(frame(3)==0xffff0000U && frame(4)==0xffff0000U,"The outgoing transition boundary changed");
    const auto middle=frame(5);
    require(std::abs(int((middle>>16)&255)-128)<=1 && std::abs(int(middle&255)-128)<=1,
            "The middle of the transition did not blend both sources");
    require(frame(6)==0xff0000ffU && frame(7)==0xff0000ffU,
            "The exclusive transition end prevented or changed the incoming frame");
    require(document.sequenceProject==original,"Frame rendering changed the project");
    generated_boundaries(0,{1,24},{24,1},1,1,1,2);
    generated_boundaries(-50,{1,1000},{30,1},-17,1,1,2);
    constexpr std::int64_t large=std::int64_t{1}<<60;
    generated_boundaries(large,{1,24},{24,1},large+1,1,1,2);
}

// The fixture contains six real PCM packets: [0,20 ms), a 20 ms gap,
// then [40,80 ms). The declared 100 ms source exposes an absent tail to
// distinguish an internal gap from unavailable transition handles.
Document audio_fixture(std::vector<std::uint8_t> bytes) {
    Document document;document.extent={2,2};
    TimelineAudioStream stream;stream.id="stream";stream.streamIndex=0;stream.timeBase={1,1000};
    stream.durationTicks=100;stream.codec.identifier="pcm_s16le";stream.sampleRate=8000;
    stream.channelCount=1;stream.channelLayout="mono";stream.sampleFormat="s16";stream.bitDepth=16;
    TimelineMediaRepresentation representation;representation.id="representation";representation.ownedMediaId="media";
    representation.timeBase={1,1000};representation.durationTicks=100;representation.container.identifier="matroska";
    representation.container.mimeType="audio/x-matroska";representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource source;source.id="source";source.originalRepresentationId=source.activeRepresentationId="representation";
    source.representations.push_back(std::move(representation));
    TimelineProject project;project.id="project";project.activeSequenceId="root";project.mediaSources.push_back(std::move(source));
    const auto sequence=[](const char* id) {
        TimelineSequence result;result.id=id;result.timeBase={1,1000};result.editingFrameRate={25,1};
        result.durationTicks=100;result.canvasExtent={2,2};result.audioSampleRate=8000;result.audioChannelLayout="stereo";
        return result;
    };
    auto root=sequence("root"),child=sequence("child");
    TimelineAudioTrack child_track;child_track.properties.id="child-track";
    TimelineAudioClip media;media.properties.id="media-clip";media.properties.source=TimelineMediaReference{"source","stream"};
    media.properties.timelineRange={0,100};media.properties.sourceRange={0,100};child_track.clips.push_back(std::move(media));
    child.tracks.emplace_back(std::move(child_track));
    TimelineAudioTrack root_track;root_track.properties.id="root-track";
    TimelineAudioClip nested;nested.properties.id="nested";
    nested.properties.source=TimelineSequenceReference{"child",TimelineStreamKind::Audio};
    nested.properties.timelineRange={0,100};nested.properties.sourceRange={0,100};root_track.clips.push_back(std::move(nested));
    root.tracks.emplace_back(std::move(root_track));project.sequences={std::move(root),std::move(child)};
    document.sequenceProject=std::move(project);
    document.sequenceMedia.push_back({"media","audio/x-matroska",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});return document;
}

void audio_boundaries(const SequenceRenderPolicy& policy,const std::filesystem::path& fixture) {
    const auto encoded=iiFileProvider::native::File::read(fixture,64U*1024U);
    auto document=audio_fixture(std::vector<std::uint8_t>(encoded.begin(),encoded.end()));
    const auto original=document.sequenceProject;
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid timestamp gap fixture");
    const auto render=[&](const char* id,TimelineTickRange range) {
        return render_sequence_audio({document,id,range,policy,{}});
    };
    const auto direct=render("child",{0,80}),nested=render("root",{0,80});
    if (!direct) throw std::runtime_error(direct.error());
    if (!nested) throw std::runtime_error(nested.error());
    require(direct->samples.size()==1280 && nested->samples.size()==1280,"Unexpected PCM output size");
    require(std::ranges::any_of(direct->samples.begin(),direct->samples.begin()+320,
                                [](float value){return std::abs(value)>0.001f;}),"Audio before the gap is silent");
    require(std::ranges::all_of(direct->samples.begin()+320,direct->samples.begin()+640,
                                [](float value){return value==0;}),"The timestamp gap is not silent");
    require(std::ranges::any_of(direct->samples.begin()+640,direct->samples.end(),
                                [](float value){return std::abs(value)>0.001f;}),"Audio after the gap is silent");
    for (std::size_t i=0;i<direct->samples.size();++i)
        require(std::abs(direct->samples[i]-nested->samples[i])<0.00002f,"Nested audio changed the gap or waveform");
    require(!render("child",{80,10}),"Missing source audio beyond the final chunk was silently filled");
    require(document.sequenceProject==original,"Audio rendering changed the project");
}
} // namespace

int main(int argc,char** argv) try {
    require(argc==3,"Render policy and timestamp gap fixture are required");
    const auto bytes=iiFileProvider::native::File::read(argv[1],64U*1024U);
    const auto policy=parse_sequence_render_policy(bytes);require(bool(policy),"Cannot read render policy");
    frame_boundaries(*policy);audio_boundaries(*policy,argv[2]);
    std::cout<<"SEQUENCE_RENDER_BOUNDARIES_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

#include <Application/SequenceAudioRender.h>
#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// The owned WAV has an asymmetric, changing waveform so reversal, resampling
// and channel handling cannot pass by returning silence or a constant tone.
std::vector<std::uint8_t> wave() {
    std::vector<std::uint8_t> bytes;
    const auto text=[&](std::string_view value){bytes.insert(bytes.end(),value.begin(),value.end());};
    const auto u16=[&](std::uint16_t value){for (unsigned n=0;n<2;++n) bytes.push_back(std::uint8_t(value>>(8*n)));};
    const auto u32=[&](std::uint32_t value){for (unsigned n=0;n<4;++n) bytes.push_back(std::uint8_t(value>>(8*n)));};
    text("RIFF");u32(36+160);text("WAVEfmt ");u32(16);u16(1);u16(1);u32(8000);u32(16000);u16(2);u16(16);
    text("data");u32(160);
    for (int i=0;i<80;++i) u16(std::uint16_t(std::int16_t((i-40)*512)));
    return bytes;
}

TimelineSequence sequence(std::string id,std::uint32_t sample_rate) {
    TimelineSequence result;result.id=std::move(id);result.timeBase={1,8000};result.editingFrameRate={100,1};
    result.durationTicks=80;result.workArea=TimelineTickRange{0,80};result.canvasExtent={2,2};
    result.audioSampleRate=sample_rate;result.audioChannelLayout="stereo";return result;
}

// The root refers to a 16 kHz middle sequence, which refers to an 8 kHz child
// with document-owned PCM. The same project can render each level directly.
Document fixture() {
    Document document;document.extent={2,2};
    document.assets.emplace_back(RasterAsset{"art",makeRasterLayer(2,2,0xff123456U)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"art"}});
    TimelineAudioStream stream;stream.id="stream";stream.streamIndex=0;stream.timeBase={1,8000};
    stream.durationTicks=80;stream.codec.identifier="pcm_s16le";stream.sampleRate=8000;
    stream.channelCount=1;stream.channelLayout="mono";stream.sampleFormat="s16";stream.bitDepth=16;
    TimelineMediaRepresentation representation;representation.id="representation";representation.ownedMediaId="media";
    representation.timeBase={1,8000};representation.durationTicks=80;representation.container.identifier="wav";
    representation.container.mimeType="audio/wav";representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource source;source.id="source";source.originalRepresentationId=source.activeRepresentationId="representation";
    source.representations.push_back(std::move(representation));
    TimelineProject project;project.id="project";project.activeSequenceId="root";project.mediaSources.push_back(std::move(source));
    auto root=sequence("root",8000),middle=sequence("middle",16000),child=sequence("child",8000);
    TimelineAudioTrack child_track;child_track.properties.id="child-track";
    TimelineAudioClip child_clip;child_clip.properties.id="child-clip";
    child_clip.properties.source=TimelineMediaReference{"source","stream"};
    child_clip.properties.timelineRange={0,80};child_clip.properties.sourceRange={0,80};
    child_clip.mix.fadeInTicks=8;child_clip.mix.pan=.25;
    child_track.clips.push_back(std::move(child_clip));child.tracks.emplace_back(std::move(child_track));
    const auto connect=[](TimelineSequence& parent,std::string track_id,std::string clip_id,std::string child_id) {
        TimelineAudioTrack track;track.properties.id=std::move(track_id);
        TimelineAudioClip clip;clip.properties.id=std::move(clip_id);
        clip.properties.source=TimelineSequenceReference{std::move(child_id),TimelineStreamKind::Audio};
        clip.properties.timelineRange={0,80};clip.properties.sourceRange={0,80};
        track.clips.push_back(std::move(clip));parent.tracks.emplace_back(std::move(track));
    };
    connect(middle,"middle-track","middle-clip","child");connect(root,"root-track","root-clip","middle");
    project.sequences={std::move(root),std::move(middle),std::move(child)};
    document.sequenceProject=std::move(project);
    document.sequenceMedia.push_back({"media","audio/wav",std::make_shared<const std::vector<std::uint8_t>>(wave())});
    return document;
}

SequenceAudio render(const Document& document,std::string id,TimelineTickRange range,const SequenceRenderPolicy& policy) {
    auto result=render_sequence_audio({document,std::move(id),range,policy,{}});
    if (!result) throw std::runtime_error(result.error());
    return std::move(*result);
}

void close(float actual,float expected,const char* message) {
    if (std::abs(actual-expected)>0.00002f) throw std::runtime_error(message);
}

// Identity through two levels must equal the direct child mix even with a
// different intermediate sample rate. The request never mutates its project.
void nested_contract(const SequenceRenderPolicy& policy) {
    auto document=fixture();const auto original=document.sequenceProject;
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested audio fixture");
    const auto direct=render(document,"child",{0,80},policy);
    const auto nested=render(document,"root",{0,80},policy);
    require(direct.samples.size()==160 && nested.samples.size()==direct.samples.size() && nested.channels==2,
            "Nested audio dimensions differ from the child mix");
    for (std::size_t i=0;i<direct.samples.size();++i) close(nested.samples[i],direct.samples[i],"Nested audio changed the child mix");
    require(document.sequenceProject==original,"Rendering changed the sequence project");

    auto& root=document.sequenceProject->sequences[0];
    auto& clip=std::get<TimelineAudioTrack>(root.tracks[0]).clips[0];
    const auto middle=render(document,"middle",{0,80},policy);
    require(middle.samples.size()==320,"The intermediate sequence sample grid is incorrect");
    clip.properties.playbackRate={-1,1};
    const auto reverse=render(document,"root",{0,80},policy);
    for (std::size_t frame=0;frame<80;++frame) for (std::size_t channel=0;channel<2;++channel)
        close(reverse.samples[frame*2+channel],middle.samples[(159-frame*2)*2+channel],"Nested reverse playback is incorrect");

    clip.properties.playbackRate={2,1};clip.properties.preservePitch=false;
    clip.properties.timelineRange={0,40};root.durationTicks=40;root.workArea=TimelineTickRange{0,40};
    const auto faster=render(document,"root",{0,40},policy);
    for (std::size_t frame=0;frame<40;++frame) for (std::size_t channel=0;channel<2;++channel)
        close(faster.samples[frame*2+channel],direct.samples[frame*4+channel],"Nested speed mapping is incorrect");

    clip.properties.playbackRate={1,1};clip.properties.preservePitch=true;clip.properties.loopMode=TimelineLoopMode::Repeat;
    clip.properties.timelineRange={0,160};root.durationTicks=160;root.workArea=TimelineTickRange{0,160};
    const auto loop=render(document,"root",{0,160},policy);
    for (std::size_t frame=0;frame<160;++frame) for (std::size_t channel=0;channel<2;++channel)
        close(loop.samples[frame*2+channel],direct.samples[(frame%80)*2+channel],"Nested loop mapping is incorrect");
}

// A child transition and solo selection must produce the same samples whether
// the child is rendered directly or through its parent and grandparent.
void transition_and_guards(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto& child=document.sequenceProject->sequences[2];
    auto& track=std::get<TimelineAudioTrack>(child.tracks[0]);
    auto second=track.clips[0];second.properties.id="child-second";
    track.clips[0].properties.timelineRange={0,40};track.clips[0].properties.sourceRange={0,40};
    track.clips[0].mix.fadeInTicks=0;second.mix.fadeInTicks=0;
    second.properties.timelineRange={40,40};second.properties.sourceRange={40,40};track.clips.push_back(std::move(second));
    TimelineTransition transition;transition.id="audio-fade";transition.typeId="builtin.equal-power-fade";
    transition.fromClipId="child-clip";transition.toClipId="child-second";transition.timelineRange={36,8};
    transition.alignment=TimelineTransitionAlignment::CenteredOnCut;track.transitions.push_back(std::move(transition));
    auto muted=track;muted.properties.id="muted-track";muted.properties.muted=true;
    muted.clips[0].properties.id="muted-first";muted.clips[1].properties.id="muted-second";muted.transitions.clear();
    child.tracks.emplace_back(std::move(muted));
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested audio transition fixture");
    const auto direct=render(document,"child",{0,80},policy),nested=render(document,"root",{0,80},policy);
    for (std::size_t i=0;i<direct.samples.size();++i) close(nested.samples[i],direct.samples[i],"Nested transition differs from the direct child mix");
    auto limited=policy;limited.maximum_audio_work=8;
    require(!render_sequence_audio({document,"root",{0,80},limited,{}}),"Nested audio ignored the shared work budget");
    require(!render_sequence_audio({document,"root",{0,80},policy,[]{return true;}}),"Nested audio ignored cancellation");
    auto& inner=std::get<TimelineAudioTrack>(child.tracks[0]).clips[0];
    TimelineEffect unsupported;unsupported.id="unsupported";unsupported.pluginId="unknown";inner.properties.effects.push_back(unsupported);
    require(!render_sequence_audio({document,"root",{0,80},policy,{}}),"Nested audio silently ignored an unsupported effect");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(fixture()) && artwork.save(std::filesystem::path{argv[3]}),"Cannot save nested audio fixture");
        return 0;
    }
    require(argc==2,"Render policy path is required");
    const auto bytes=iiFileProvider::native::File::read(argv[1],64U*1024U);
    const auto policy=parse_sequence_render_policy(bytes);require(bool(policy),"Cannot read render policy");
    nested_contract(*policy);transition_and_guards(*policy);
    std::cout<<"SEQUENCE_NESTED_AUDIO_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

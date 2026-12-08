#include <Application/SequenceRenderJob.h>
#include <Canvas/Artwork.h>
#include <Timeline/SequenceOpticalFlow.h>
#include <Video/OpticalFlow.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// A textured image shifted across both strip boundaries and frame edges makes
// a change in the SDK matcher's neighborhood observable in the output.
std::pair<RasterLayer,RasterLayer> frames(int width,int height) {
    auto first=makeRasterLayer(width,height),second=makeRasterLayer(width,height);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const auto value=std::uint32_t((x*61+y*37+x*y*19)&255);
        first.pixels[std::size_t(y)*width+x]=0xff000000U|(value<<16)|(value<<8)|value;
        if (x+1<width && y+1<height) second.pixels[std::size_t(y+1)*width+x+1]=first.pixels[std::size_t(y)*width+x];
    }
    return {std::move(first),std::move(second)};
}

RasterLayer full_reference(const RasterLayer& first,const RasterLayer& second,double phase) {
    OpticalFlowOptions options;options.searchRadius=2;options.patchRadius=1;
    options.maximumPixels=first.pixels.size();options.maximumComparisons=1000000;
    const auto flow=OpticalFlowEstimator{}(first,second,options);
    require(flow.ok(),"Cannot estimate the complete reference field");
    auto result=OpticalFlowInterpolator{}(first,second,flow.flow,phase,first.pixels.size());
    require(result.ok(),"Cannot interpolate the complete reference field");return std::move(result.pixels);
}

void strip_contract() {
    const auto [first,second]=frames(9,17);const auto expected=full_reference(first,second,0.5);
    for (const std::uint32_t rows:{1U,2U,5U,17U,64U}) {
        SequenceOpticalFlowPolicy policy{2,1,rows,1000000};std::size_t pixels=20000;
        std::uint64_t comparisons=policy.maximum_comparisons;
        auto result=interpolate_sequence_optical_flow(first,second,0.5,policy,pixels,comparisons,{});
        require(result && result->pixels==expected.pixels,"Optical-flow strips differ from the full-frame SDK reference");
    }
    SequenceOpticalFlowPolicy policy{2,1,2,1000000};std::size_t pixels=20000;std::uint64_t comparisons=1;
    require(!interpolate_sequence_optical_flow(first,second,0.5,policy,pixels,comparisons,{}),
            "Optical flow ignored the aggregate comparison budget");
    pixels=10;comparisons=1000000;
    require(!interpolate_sequence_optical_flow(first,second,0.5,policy,pixels,comparisons,{}),
            "Optical flow ignored the memory budget");
    pixels=20000;comparisons=1000000;int polls=0;
    require(!interpolate_sequence_optical_flow(first,second,0.5,policy,pixels,comparisons,[&]{return ++polls>=2;}) && polls>=2,
            "Optical flow did not stop between SDK matching strips");
}

TimelineSequence sequence(std::string id,int duration) {
    TimelineSequence value;value.id=std::move(id);value.timeBase={1,24};value.editingFrameRate={24,1};
    value.durationTicks=duration;value.workArea=TimelineTickRange{0,duration};value.canvasExtent={7,5};return value;
}

Document fixture(bool nested) {
    Document document;document.extent={7,5};
    document.assets.emplace_back(RasterAsset{"art",makeRasterLayer(7,5,0xff000000U)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"art"}});
    auto root=sequence("root",4),child=sequence("child",2);
    TimelineVideoTrack root_track;root_track.properties.id="root-track";
    TimelineVideoClip root_clip;root_clip.properties.id="root-clip";
    root_clip.properties.source=nested ? TimelineClipSource{TimelineSequenceReference{"child",TimelineStreamKind::Video}}
                                      : TimelineClipSource{TimelineMediaReference{"video","video-stream"}};
    root_clip.properties.timelineRange={0,4};root_clip.properties.sourceRange={0,2};
    root_clip.properties.playbackRate={1,2};root_clip.properties.videoSampling=TimelineVideoSampling::OpticalFlow;
    root_track.clips.push_back(root_clip);root.tracks.emplace_back(std::move(root_track));
    if (nested) {
        TimelineVideoTrack track;track.properties.id="child-track";
        TimelineVideoClip clip;clip.properties.id="child-clip";
        clip.properties.source=TimelineMediaReference{"video","video-stream"};
        clip.properties.timelineRange={0,2};clip.properties.sourceRange={0,2};
        track.clips.push_back(std::move(clip));child.tracks.emplace_back(std::move(track));
    }
    TimelineProject project;project.id="project";project.activeSequenceId="root";
    project.sequences.push_back(std::move(root));if (nested) project.sequences.push_back(std::move(child));
    TimelineVideoStream stream;stream.id="video-stream";stream.timeBase={1,24};stream.durationTicks=2;
    stream.codec.identifier="iisacc.raw-argb32";stream.codedExtent=stream.displayExtent={7,5};
    stream.timing.nominal=TimelineFrameRate{24,1};stream.pixelFormat="argb32";stream.bitDepth=8;
    stream.alphaMode=TimelineAlphaMode::Straight;stream.frameCount=2;
    TimelineMediaRepresentation representation;representation.id="representation";representation.ownedMediaId="media";
    representation.timeBase={1,24};representation.durationTicks=2;
    representation.container.identifier="iisacc.raw-argb32-sequence";
    representation.container.mimeType="application/vnd.iisacc.argb32-sequence";
    representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource source;source.id="video";source.originalRepresentationId=source.activeRepresentationId=representation.id;
    source.representations.push_back(std::move(representation));project.mediaSources.push_back(std::move(source));
    document.sequenceProject=std::move(project);
    std::vector<std::uint8_t> bytes{'I','I','S','A','R','G','B','1'};
    const auto put=[&](std::uint32_t value) {for (unsigned n=0;n<4;++n) bytes.push_back(std::uint8_t(value>>(8*n)));};
    put(7);put(5);put(2);put(0);
    const auto [first,second]=frames(7,5);
    for (const auto pixel:first.pixels) put(pixel);
    for (const auto pixel:second.pixels) put(pixel);
    document.sequenceMedia.push_back({"media","application/vnd.iisacc.argb32-sequence",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});
    return document;
}

void render_contract(SequenceRenderPolicy policy) {
    policy.optical_flow=SequenceOpticalFlowPolicy{2,1,2,1000000};
    const auto [first,second]=frames(7,5);const auto expected=full_reference(first,second,0.5);
    for (const bool nested:{false,true}) {
        const auto document=fixture(nested);require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid flow fixture");
        auto image=render_sequence_frame({document,"root",1,policy,{},{}});
        require(image && image->pixels==expected.pixels,"Sequence optical flow did not match the full-frame reference");
        auto no_policy=policy;no_policy.optical_flow.reset();
        require(!render_sequence_frame({document,"root",1,no_policy,{},{}}),"Optical flow ran without an explicit policy");
        auto low_budget=policy;low_budget.optical_flow->maximum_comparisons=1;
        require(!render_sequence_frame({document,"root",1,low_budget,{},{}}),"Sequence optical flow ignored its work budget");
    }
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(fixture(true)) && artwork.save(std::filesystem::path{argv[3]}),"Cannot save flow fixture");
        return 0;
    }
    require(argc==2,"Render policy path is required");
    const auto bytes=iiFileProvider::native::File::read(argv[1],64U*1024U);
    auto policy=parse_sequence_render_policy(bytes);require(bool(policy) && bool(policy->optical_flow),"Cannot read optical-flow policy");
    strip_contract();render_contract(*policy);
    std::cout<<"SEQUENCE_OPTICAL_FLOW_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

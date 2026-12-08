#include <Application/SequenceCaptionRaster.h>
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

void add_video(Document& document,const std::string& id,std::uint32_t color,bool changing=false) {
    std::vector<std::uint8_t> bytes{'I','I','S','A','R','G','B','1'};
    const auto put=[&](std::uint32_t value) {for (unsigned n=0;n<4;++n) bytes.push_back(std::uint8_t(value>>(8*n)));};
    put(2);put(2);put(12);put(0);
    for (int frame=0;frame<12;++frame) for (int pixel=0;pixel<4;++pixel)
        put(changing && frame==1 ? 0xff00ff00U : color);
    TimelineVideoStream stream;stream.id=id+"-stream";stream.timeBase={1,24};stream.durationTicks=12;
    stream.codec.identifier="iisacc.raw-argb32";stream.codedExtent=stream.displayExtent={2,2};
    stream.timing.nominal=TimelineFrameRate{24,1};stream.pixelFormat="argb32";stream.bitDepth=8;
    stream.alphaMode=TimelineAlphaMode::Straight;stream.frameCount=12;
    TimelineMediaRepresentation representation;representation.id=id+"-representation";representation.ownedMediaId=id+"-media";
    representation.timeBase={1,24};representation.durationTicks=12;
    representation.container.identifier="iisacc.raw-argb32-sequence";
    representation.container.mimeType="application/vnd.iisacc.argb32-sequence";
    representation.streams.emplace_back(std::move(stream));
    TimelineMediaSource source;source.id=id;source.originalRepresentationId=source.activeRepresentationId=representation.id;
    source.representations.push_back(std::move(representation));document.sequenceProject->mediaSources.push_back(std::move(source));
    document.sequenceMedia.push_back({id+"-media","application/vnd.iisacc.argb32-sequence",
        std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes))});
}

TimelineSequence sequence(std::string id,int width,int height) {
    TimelineSequence value;value.id=std::move(id);value.timeBase={1,24};value.editingFrameRate={24,1};
    value.durationTicks=12;value.workArea=TimelineTickRange{0,12};value.canvasExtent={width,height};return value;
}

// Root -> middle -> child includes a child dissolve, caption and an ordinary
// parent transform. The media is document-owned and is never read from disk.
Document fixture() {
    Document document;document.extent={3,2};
    document.assets.emplace_back(RasterAsset{"art",makeRasterLayer(3,2,0xff000000U)});
    document.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"art"}});
    auto root=sequence("root",3,2),middle=sequence("middle",2,2),child=sequence("child",2,2);
    const auto connect=[](TimelineSequence& parent,std::string track_id,std::string clip_id,std::string child_id) {
        TimelineVideoTrack track;track.properties.id=std::move(track_id);
        TimelineVideoClip clip;clip.properties.id=std::move(clip_id);
        clip.properties.source=TimelineSequenceReference{std::move(child_id),TimelineStreamKind::Video};
        clip.properties.timelineRange={0,12};clip.properties.sourceRange={0,12};
        track.clips.push_back(std::move(clip));parent.tracks.emplace_back(std::move(track));
    };
    connect(root,"root-track","root-clip","middle");connect(middle,"middle-track","middle-clip","child");
    std::get<TimelineVideoTrack>(root.tracks[0]).clips[0].transform.position.x=1;
    TimelineVideoTrack video;video.properties.id="child-video";
    TimelineVideoClip first;first.properties.id="red-clip";first.properties.source=TimelineMediaReference{"red","red-stream"};
    first.properties.timelineRange={0,6};first.properties.sourceRange={0,6};
    TimelineVideoClip second;second.properties.id="blue-clip";second.properties.source=TimelineMediaReference{"blue","blue-stream"};
    second.properties.timelineRange={6,6};second.properties.sourceRange={6,6};video.clips={first,second};
    TimelineTransition transition;transition.id="child-cross";transition.typeId="builtin.cross-dissolve";
    transition.fromClipId="red-clip";transition.toClipId="blue-clip";transition.timelineRange={5,2};
    transition.alignment=TimelineTransitionAlignment::CenteredOnCut;video.transitions.push_back(transition);
    TimelineSubtitleTrack subtitles;subtitles.properties.id="child-subtitle";
    TimelineSubtitleClip caption;caption.properties.id="child-caption";caption.text="child text";
    caption.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,{1,24},{}};
    caption.properties.timelineRange={3,5};caption.properties.sourceRange={0,5};subtitles.clips.push_back(caption);
    child.tracks.emplace_back(std::move(video));child.tracks.emplace_back(std::move(subtitles));
    TimelineProject project;project.id="project";project.activeSequenceId="root";
    project.sequences={std::move(root),std::move(middle),std::move(child)};document.sequenceProject=std::move(project);
    add_video(document,"red",0xffff0000U,true);add_video(document,"blue",0xff0000ffU);return document;
}

std::vector<SequenceCaptionBitmap> bitmap() {
    return {{"child-subtitle","child-caption",0,0,
             std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xffffffffU}}),"child"}};
}

RasterLayer render(const Document& document,std::uint64_t frame,const SequenceRenderPolicy& policy,
                   const std::vector<SequenceCaptionBitmap>& images) {
    auto result=render_sequence_frame({document,"root",frame,policy,{},images});
    if (!result) throw std::runtime_error(result.error());
    return std::move(*result);
}

void nested_composition(const SequenceRenderPolicy& policy) {
    auto document=fixture();const auto original=document.sequenceProject;
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested video fixture");
    const auto plan=plan_sequence_frame({document,"root",6,4096,128,4096});
    require(plan && plan->nested_frames.size()==2 && plan->sources.size()==2 &&
            plan->nested_frames.back().sequence_id=="child" && plan->nested_frames.back().frame==6 &&
            plan->nested_frames.back().captions.size()==1,"Nested transition/caption frame plan is incomplete");
    const auto images=bitmap();
    require(render(document,0,policy,images).pixels[2]==0xffff0000U,
            "An inactive nested transition or caption blocked an earlier frame");
    const auto middle=render(document,6,policy,images);
    require(middle.pixels[1]==0xffffffffU && middle.pixels[0]==0 &&
            std::abs(int((middle.pixels[2]>>16)&255)-128)<=1 && std::abs(int(middle.pixels[2]&255)-128)<=1,
            "Nested caption placement or cross-dissolve composition is incorrect");
    const auto after=render(document,8,policy,images);
    require(after.pixels[1]==0xff0000ffU && after.pixels[2]==0xff0000ffU,
            "An ended nested caption or transition affected a later frame");
    require(!render_sequence_frame({document,"root",6,policy,{},std::span<const SequenceCaptionBitmap>{}}),
            "A missing nested caption bitmap was silently ignored");
    require(original==document.sequenceProject,"Nested rendering changed the document project");

    // A parent effect must act on the already-painted child, including text.
    auto& root_clip=std::get<TimelineVideoTrack>(document.sequenceProject->sequences[0].tracks[0]).clips[0];
    TimelineEffect invert;invert.id="invert";invert.pluginId="iiGraphicAdjust.invert";
    root_clip.properties.effects.push_back(invert);
    require(render(document,4,policy,images).pixels[1]==0xff000000U,
            "The parent effect was applied before the nested caption");
    root_clip.properties.effects.clear();

    // A child that contains captions but no media must still produce a frame.
    auto& child=document.sequenceProject->sequences[2];child.tracks.erase(child.tracks.begin());
    const auto text_only=render(document,4,policy,images);
    require(text_only.pixels[1]==0xffffffffU && text_only.pixels[2]==0,
            "A caption-only nested sequence disappeared");
    require(original!=document.sequenceProject,"The fixture did not exercise detached project changes");
}

void nested_sampling(const SequenceRenderPolicy& policy) {
    auto document=fixture();auto& root=document.sequenceProject->sequences[0];root.durationTicks=24;
    root.workArea=TimelineTickRange{0,24};auto& clip=std::get<TimelineVideoTrack>(root.tracks[0]).clips[0];
    clip.properties.timelineRange.duration=24;clip.properties.playbackRate={1,2};
    clip.properties.videoSampling=TimelineVideoSampling::Blend;
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested frame blend fixture");
    const auto result=render(document,1,policy,{});
    require(std::abs(int((result.pixels[2]>>16)&255)-128)<=1 &&
            std::abs(int((result.pixels[2]>>8)&255)-128)<=1 && (result.pixels[2]&255)==0,
            "Nested frame blending did not blend complete child outputs");
    // An explicit time map supplies the speed itself; the model rejects a
    // simultaneous non-unit playback rate as ambiguous.
    clip.properties.playbackRate={1,1};
    clip.properties.timeMap={{0,0,TimelineKeyframeInterpolation::Bezier,{}, {8,4}},
                             {24,12,TimelineKeyframeInterpolation::Linear,{-8,-4}, {}}};
    require(validateTimelineProject(*document.sequenceProject).ok(),"Invalid nested Bezier sampling fixture");
    const auto curved=render(document,1,policy,{});
    require(std::abs(int((curved.pixels[2]>>16)&255)-128)<=1 &&
            std::abs(int((curved.pixels[2]>>8)&255)-128)<=1,
            "Nested Bezier interpolation lost its exact source-time phase");
    auto& subtitles=std::get<TimelineSubtitleTrack>(document.sequenceProject->sequences[2].tracks[1]);
    subtitles.clips[0].properties.timelineRange={1,1};subtitles.clips[0].properties.sourceRange={0,1};
    const auto with_caption=render(document,1,policy,bitmap());
    require(((with_caption.pixels[1]>>16)&255)==255 &&
            std::abs(int((with_caption.pixels[1]>>8)&255)-128)<=1 &&
            std::abs(int(with_caption.pixels[1]&255)-128)<=1,
            "Nested frame interpolation did not blend a caption present in only one child frame");
}

void native_caption_preparation(const SequenceRenderPolicy& policy) {
    auto document=fixture();const std::array<std::uint64_t,2> frames{3,6};
    const SequenceCaptionPolicy text_policy{3000,"New Caption","test",5000,0,0,10000};
    std::size_t paints=0;
    SequenceCaptionTextBackend backend{
        [](ii::gui::TextRun run)->std::expected<ii::gui::TextMetrics,std::string> {
            return ii::gui::TextMetrics{run.bounds.width,1};
        },
        [&](ii::gui::TextRun run)->std::expected<ii::gui::TextBitmap,std::string> {
            ++paints;const auto width=std::uint32_t(run.bounds.width),height=std::uint32_t(run.bounds.height);
            return ii::gui::TextBitmap{width,height,std::vector<std::uint8_t>(std::size_t(width)*height*4,255)};
        }
    };
    auto images=rasterize_sequence_frame_captions(document,"root",frames,&text_policy,policy.maximum_items,
        policy.maximum_matches,policy.maximum_media_bytes,policy.maximum_total_pixels,backend);
    require(images && images->size()==1 && paints==1 && images->front().sequence_id=="child" &&
            images->front().pixels->width==2,"Nested native caption preparation did not deduplicate or use child extent");
    require(render(document,6,policy,*images).pixels[4]==0xffffffffU,
            "Prepared nested caption did not reach the rendered frame");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(fixture()) && artwork.save(std::filesystem::path{argv[3]}),"Cannot save nested video fixture");
        return 0;
    }
    require(argc==2,"Render policy path is required");
    const auto bytes=iiFileProvider::native::File::read(argv[1],64U*1024U);
    const auto policy=parse_sequence_render_policy(bytes);require(bool(policy),"Cannot read render policy");
    nested_composition(*policy);nested_sampling(*policy);native_caption_preparation(*policy);
    std::cout<<"SEQUENCE_NESTED_VIDEO_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

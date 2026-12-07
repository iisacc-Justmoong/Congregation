#include <Application/SequenceCaptionRaster.h>
#include <Timeline/SequenceFrameComposite.h>
#include <Timeline/SequenceFramePlan.h>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
TimelineSubtitleClip caption(const char* id,std::int64_t start,std::int64_t duration) {
    TimelineSubtitleClip value;value.properties.id=id;
    value.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,{1,1000},{}};
    value.properties.timelineRange={start,duration};value.properties.sourceRange={0,duration};value.text=id;
    return value;
}
TimelineSequence sequence() {
    TimelineSequence result;result.id="sequence";result.timeBase={1,1000};result.editingFrameRate={25,1};
    result.startTicks=-100;result.durationTicks=3000;result.canvasExtent={640,360};
    TimelineSubtitleTrack track;track.properties.id="captions";track.properties.opacity=.5;
    track.clips={caption("first",-100,1000),caption("second",900,1000)};
    result.tracks.emplace_back(std::move(track));return result;
}
}
int main() {
    auto source=sequence();
    const auto first=select_sequence_frame_captions(source,24,24,64);
    const auto second=select_sequence_frame_captions(source,25,25,64);
    require(first && first->size()==1 && first->front().clip.properties.id=="first" &&
            second && second->size()==1 && second->front().clip.properties.id=="second",
            "caption selection did not use half-open frame boundaries");
    const auto both=select_sequence_frame_captions(source,24,25,64);
    require(both && both->size()==2,"caption interval failed to include both cues");
    auto muted=source;std::get<TimelineSubtitleTrack>(muted.tracks[0]).properties.muted=true;
    const auto none=select_sequence_frame_captions(muted,24,24,64);
    require(none && none->empty(),"muted captions were selected");
    require(!select_sequence_frame_captions(source,0,1,1),"caption item budget was ignored");
    auto unsupported=source;auto& bad=std::get<TimelineSubtitleTrack>(unsupported.tracks[0]).clips.front();
    bad.markup="<b>first</b>";
    require(!select_sequence_frame_captions(unsupported,0,0,64),"unsupported caption markup was dropped");

    SequenceCaptionPolicy policy{3000,"New Caption","Pretendard",400,500,700,3500};
    std::size_t measured=0,painted=0;
    SequenceCaptionTextBackend backend{
        [&](ii::gui::TextRun run) -> std::expected<ii::gui::TextMetrics,std::string> {
            ++measured;require(run.text=="first" && run.font_family=="Pretendard" &&
                               run.alignment==ii::gui::TextAlignment::center,"wrong caption paint input");
            return ii::gui::TextMetrics{100,10};
        },
        [&](ii::gui::TextRun run) -> std::expected<ii::gui::TextBitmap,std::string> {
            ++painted;const auto w=std::uint32_t(run.bounds.width),h=std::uint32_t(run.bounds.height);
            ii::gui::TextBitmap image{w,h,std::vector<std::uint8_t>(std::size_t(w)*h*4)};
            for (std::size_t i=0;i<image.rgba.size();i+=4) {
                image.rgba[i]=200;image.rgba[i+1]=100;image.rgba[i+2]=50;image.rgba[i+3]=128;
            }
            return image;
        }
    };
    auto bitmaps=rasterize_sequence_captions(source,24,24,&policy,64,50000,backend);
    require(bitmaps && bitmaps->size()==1 && measured==1 && painted==1 &&
            bitmaps->front().x==32 && bitmaps->front().y==325 &&
            bitmaps->front().pixels->width==576 && bitmaps->front().pixels->height==10 &&
            bitmaps->front().pixels->pixels.front()==0x40c86432U,
            "detached caption raster did not preserve geometry, color and track opacity");
    require(!rasterize_sequence_captions(source,24,24,&policy,64,100,backend),
            "caption raster ignored the pixel budget");
    auto styled=source;std::get<TimelineSubtitleTrack>(styled.tracks[0]).clips.front().style.italic=true;
    require(!rasterize_sequence_captions(styled,24,24,&policy,64,50000,backend),
            "unsupported caption style was silently discarded");

    SequenceFramePlan plan;plan.sequence_id="root";plan.extent={2,2};
    plan.sequences.push_back({"root",{2,2},{"video"}});
    SequenceFrameStage stage;stage.sequence_id="root";stage.track_id="video";
    stage.clip.properties.id="video-clip";stage.clip.properties.name="Video";
    SequenceFrameSource image;image.path.push_back(stage);plan.sources.push_back(image);
    plan.captions.push_back(first->front());
    const std::vector<std::shared_ptr<const RasterLayer>> decoded{
        std::make_shared<const RasterLayer>(RasterLayer{2,2,{0xffff0000U,0xffff0000U,0xffff0000U,0xffff0000U}})};
    std::vector<SequenceCaptionBitmap> overlays{{"captions","first",1,1,
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0x80ffffffU}})}};
    const auto compose=[&] {return composite_sequence_frame({plan,decoded,SequenceTrackOrder::first_is_bottom,
        SequenceCropUnits::pixels,SequenceSkewUnits::factor,8,64,64,{},overlays});};
    const auto result=compose();
    require(result && result->pixels==std::vector<std::uint32_t>{0xffff0000U,0xffff0000U,0xffff0000U,0xffff8080U},
            "caption pixels were not source-over composited at the specified position");
    overlays.front().clip_id="other";require(!compose(),"missing caption raster was silently ignored");
    overlays.front().clip_id="first";overlays.front().x=2;require(!compose(),"out-of-bounds caption raster was accepted");
    overlays.front().x=1;overlays.push_back(overlays.front());require(!compose(),"duplicate caption raster was accepted");
    require(decoded.front()->pixels.front()==0xffff0000U,"caption composition mutated source pixels");
    return 0;
}

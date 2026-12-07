#include <Application/SequenceCaptionRaster.h>
#include <Canvas/Artwork.h>
#include <Timeline/SequenceFrameComposite.h>
#include <Timeline/SequenceFramePlan.h>
#include <iiSharedCanvas>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
TimelineSubtitleClip caption(const char* id,const char* content) {
    TimelineSubtitleClip value;value.properties.id=id;value.text=content;
    value.properties.source=TimelineGeneratedReference{"text",TimelineStreamKind::Subtitle,{1,24},{}};
    value.properties.timelineRange={10,10};value.properties.sourceRange={0,10};return value;
}
Document document() {
    Document result;result.extent={2,2};
    result.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xff123456U)});
    result.layers.emplace_back(StaticBitmapLayer{LayerProperties{"layer","Layer"},StaticSource{"pixels"}});
    TimelineProject project;project.id="project";project.activeSequenceId="sequence";
    TimelineSequence sequence;sequence.id="sequence";sequence.timeBase={1,24};sequence.editingFrameRate={24,1};
    sequence.durationTicks=100;sequence.canvasExtent={2,2};
    TimelineSubtitleTrack first;first.properties.id="track-a";first.clips.push_back(caption("caption-a","A"));
    TimelineSubtitleTrack second;second.properties.id="track-b";second.clips.push_back(caption("caption-b","B"));
    sequence.tracks.emplace_back(std::move(first));sequence.tracks.emplace_back(std::move(second));
    project.sequences.push_back(std::move(sequence));result.sequenceProject=std::move(project);return result;
}
}
int main(int argc,char** argv) {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(document()) && artwork.save(std::filesystem::path{argv[3]}),"cannot save multi-caption fixture");
        return 0;
    }
    auto input=document();require(validateTimelineProject(*input.sequenceProject).ok(),"invalid multi-caption project");
    const auto plan=plan_sequence_frame({input,"sequence",15,128,64,1024});
    require(plan && plan->captions.size()==2 && plan->captions[0].track_id=="track-a" &&
            plan->captions[1].track_id=="track-b","concurrent caption tracks were not planned in track order");
    std::vector<std::shared_ptr<const RasterLayer>> decoded;
    std::vector<SequenceCaptionBitmap> bitmaps{
        {"track-a","caption-a",0,0,std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xffff0000U}})},
        {"track-b","caption-b",1,1,std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xff0000ffU}})}};
    const auto compose=[&](SequenceTrackOrder order) {return composite_sequence_frame({*plan,decoded,order,
        SequenceCropUnits::pixels,SequenceSkewUnits::factor,4,64,64,{},bitmaps});};
    const auto separate=compose(SequenceTrackOrder::first_is_bottom);
    require(separate && separate->pixels==std::vector<std::uint32_t>{0xffff0000U,0,0,0xff0000ffU},
            "both enabled caption rasters did not reach their positions");
    bitmaps[1].x=0;bitmaps[1].y=0;
    const auto first_bottom=compose(SequenceTrackOrder::first_is_bottom);
    const auto first_top=compose(SequenceTrackOrder::first_is_top);
    require(first_bottom && first_bottom->pixels[0]==0xff0000ffU && first_top && first_top->pixels[0]==0xffff0000U,
            "overlapping caption tracks did not honor the explicit track order");
    bitmaps.pop_back();require(!compose(SequenceTrackOrder::first_is_bottom),"an unavailable active caption was silently ignored");
    bitmaps.push_back(bitmaps.front());require(!compose(SequenceTrackOrder::first_is_bottom),"duplicate bitmap identities were accepted");

    auto sequence=input.sequenceProject->sequences.front();sequence.canvasExtent={640,360};
    const SequenceCaptionPolicy policy{3000,"New Caption","Pretendard",400,500,700,3500};
    std::size_t measurements=0,paints=0;
    const SequenceCaptionTextBackend backend{
        [&](ii::gui::TextRun) -> std::expected<ii::gui::TextMetrics,std::string> {++measurements;return ii::gui::TextMetrics{10,10};},
        [&](ii::gui::TextRun run) -> std::expected<ii::gui::TextBitmap,std::string> {
            ++paints;const auto w=std::uint32_t(run.bounds.width),h=std::uint32_t(run.bounds.height);
            return ii::gui::TextBitmap{w,h,std::vector<std::uint8_t>(std::size_t(w)*h*4)};
        }};
    const auto rasters=rasterize_sequence_captions(sequence,15,15,&policy,128,50000,backend);
    require(rasters && rasters->size()==2 && measurements==2 && paints==2 &&
            (*rasters)[0].track_id=="track-a" && (*rasters)[1].track_id=="track-b",
            "the UI-owned text backend did not prepare both captions");
    return 0;
}

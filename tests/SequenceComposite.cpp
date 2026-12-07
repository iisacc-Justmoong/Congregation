#include <Timeline/SequenceFrameComposite.h>

#include <memory>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

// The source times are decimal integer rationals and may include a negative
// numerator. The detached composition must blend exactly the requested frames
// and reject invalid timing without changing its inputs.
int main() {
    SequenceFramePlan plan;
    plan.sequence_id="root";
    plan.extent={1,1};
    plan.sequences.push_back({"root",{1,1},{"video"}});
    SequenceFrameStage stage;
    stage.sequence_id="root";
    stage.track_id="video";
    stage.clip.properties.id="clip";
    stage.clip.properties.name="Clip";

    TimelineFrameInterpolation lower;
    lower.clipId="clip";
    lower.lowerFrameIndex=10;
    lower.upperFrameIndex=11;
    lower.lowerSampleTime={"-1","2"};
    lower.upperSampleTime={"3","2"};
    lower.sourcePosition={1,2};
    SequenceFrameSource first;
    first.path.push_back(stage);
    first.match.sourceFrameIndex=10;
    first.match.interpolationPath.push_back(lower);
    auto second=first;
    second.match.sourceFrameIndex=11;
    second.match.interpolationPath.front().upper=true;
    plan.sources={first,second};
    const std::vector<std::shared_ptr<const RasterLayer>> pixels{
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xffff0000U}}),
        std::make_shared<const RasterLayer>(RasterLayer{1,1,{0xff0000ffU}})};
    const auto request=[&] {
        return SequenceCompositeRequest{plan,pixels,SequenceTrackOrder::first_is_bottom,
            SequenceCropUnits::pixels,SequenceSkewUnits::factor,8,64,64,{}};
    };
    const auto image=composite_sequence_frame(request());
    require(bool(image) && image->pixels==std::vector<std::uint32_t>{0xff800080U},
            "Halfway frame interpolation did not preserve both source colors");

    plan.sources.front().match.interpolationPath.front().lowerSampleTime.denominator="0";
    require(!composite_sequence_frame(request()),"A zero sample-time denominator was accepted");
    plan.sources.front().match.interpolationPath.front().lowerSampleTime={"1x","2"};
    require(!composite_sequence_frame(request()),"A malformed sample time was accepted");
    require(pixels.front()->pixels.front()==0xffff0000U,"Composition mutated a source frame");
    return 0;
}

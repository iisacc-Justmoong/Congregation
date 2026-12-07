#include <Timeline/TimelineSnap.h>
#include <iiSharedCanvas>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

// Exercises value-only planning without opening a window or a target app.
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    Document document; document.timeline.frameCount=10;
    VideoLayer video{{"video","Video"},StaticSource{"source"}};
    video.properties.frameRange=LayerFrameRange{2,7}; video.properties.visible=false;
    document.layers.emplace_back(video);
    document.frames={{1,{{"video","source"}}},{5,{{"video","source"}}}};
    AudioTrackLayer audio; audio.id="audio"; audio.clips.push_back({"clip","Audio","sound",4,3});
    document.audioTracks.push_back(audio);
    const auto before=document.timeline.frameCount;
    auto targets=TimelineSnapTargets{}.execute(document,32);
    require(targets && *targets==std::vector<double>({0,1,2,4,5,7,8,10}),
            "Targets must include sorted unique frame, exposure and audio boundaries");
    require(document.timeline.frameCount==before && document.frames[0].index==1,
            "Target collection mutated its borrowed document");
    require(!TimelineSnapTargets{}.execute(document,2),"A target allocation budget must be enforced");
    Document empty; empty.timeline.frameCount=0;
    require(!TimelineSnapTargets{}.execute(empty,32),"A document without a timeline must be rejected");

    const std::array<double,3> values{8,6,2};
    TimelineSnapQuery query{true,7.0,4.0,4.0,values,8};
    auto answer=TimelineSnapPlanner{}.execute(query);
    require(answer && answer->matched && answer->position==6.0,
            "At equal distance the earlier timeline boundary must win");
    query.position=7.6; query.tolerance_pixels=2.0;
    answer=TimelineSnapPlanner{}.execute(query);
    require(answer && answer->matched && answer->position==8.0,
            "The nearest target within the display-space tolerance must win");
    query.pixels_per_frame=10.0;
    answer=TimelineSnapPlanner{}.execute(query);
    require(answer && !answer->matched && answer->position==7.6,
            "Zooming in must preserve the screen-space tolerance");
    query.enabled=false; query.pixels_per_frame=4.0;
    answer=TimelineSnapPlanner{}.execute(query);
    require(answer && !answer->matched && answer->position==7.6,
            "Disabled snapping must leave the playhead position unchanged");
    query.enabled=true; query.pixels_per_frame=0;
    require(!TimelineSnapPlanner{}.execute(query),"A zero display scale must be rejected");
    query.pixels_per_frame=4; query.position=std::numeric_limits<double>::quiet_NaN();
    require(!TimelineSnapPlanner{}.execute(query),"A non-finite position must be rejected");
    query.position=3; query.maximum_comparisons=1;
    require(!TimelineSnapPlanner{}.execute(query),"The comparison budget must be enforced");
}

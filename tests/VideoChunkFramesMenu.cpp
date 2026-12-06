#include <Application/VideoFrameMenuState.h>
#include <iiSharedCanvas>
#include <array>
#include <stdexcept>
#include <string>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }

// Menu eligibility reads an immutable document snapshot and never owns a
// native window, input device, or callback to an application object.
int main() {
    Document doc;doc.extent={1,1};doc.timeline={{24,1},4};
    doc.assets.emplace_back(ChunkedRasterAsset{"chunks",{}});
    doc.assets.emplace_back(RasterAsset{"raster",makeRasterLayer(1,1,0)});
    LayerProperties props{"video","Video"};props.frameRange=LayerFrameRange{1,2};
    doc.layers.emplace_back(DynamicBitmapLayer{props,KeyframedSource{{0,2}}});
    doc.frames={{0,{{"video","chunks"}}},{2,{{"video","raster"}}}};
    const std::array selection{std::string{"video"}};
    const auto sparse=video_frame_menu_state(doc,selection,1,true,false,false);
    check(sparse.edit && sparse.remove,"Sparse video frame actions are unavailable");
    const auto finite=video_frame_menu_state(doc,selection,2,true,false,false);
    check(finite.edit && finite.remove,"Finite video frame actions regressed");
    check(!video_frame_menu_state(doc,selection,0,true,false,false).edit,"Hidden frame was accepted");
    check(!video_frame_menu_state(doc,selection,1,false,false,false).edit,"Busy interaction was accepted");
    check(!video_frame_menu_state(doc,selection,1,true,true,false).edit,"Selected group was accepted");
    check(!video_frame_menu_state(doc,selection,1,true,false,true).edit,"Selected mask was accepted");
    auto one=doc;layerProperties(one.layers.front()).frameRange=LayerFrameRange{1,1};
    const auto single=video_frame_menu_state(one,selection,1,true,false,false);
    check(single.edit && !single.remove,"Single frame delete availability differs");
    auto locked=doc;locked.relations.locks.setLayer("video",LayerLock::Structure);
    check(!video_frame_menu_state(locked,selection,1,true,false,false).edit,"Locked frame was accepted");
}

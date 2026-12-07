#include <Canvas/LayerSliceOverlay.h>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
bool close(double a,double b) { return std::abs(a-b)<1e-9; }
}

int main() {
    DerivedLayerSlices geometry;
    geometry.layers.push_back({"a","layer",{{2,3},{4,2}}});
    geometry.automatic.push_back({{0,0},{2,4}});
    SliceOverlayRequest request{geometry,5,7,50,50,2,3,false,16};
    const auto normal=make_slice_overlay(request);
    require(normal && normal->size()==8,"explicit and automatic outlines were not both produced");
    require(close((*normal)[0].x1,9) && close((*normal)[0].y1,16) &&
            close((*normal)[0].x2,17) && close((*normal)[0].y2,16) &&
            !(*normal)[0].automatic && (*normal)[4].automatic,
            "the viewport or pixel aspect scale was applied incorrectly");
    request.flipped=true;
    const auto flipped=make_slice_overlay(request);
    require(flipped && close((*flipped)[0].x1,33) && close((*flipped)[0].x2,41),
            "horizontal reflection did not use the viewport center");
    DerivedLayerSlices clipped; clipped.layers.push_back({"outside","layer",{{-100,-100},{101,101}}});
    const auto partial=make_slice_overlay({clipped,0,0,10,10,1,1,false,4});
    require(partial && partial->size()==2,"offscreen slice edges were not clipped");
    require(!make_slice_overlay({geometry,0,0,10,10,1,1,false,1}) &&
            !make_slice_overlay({geometry,0,0,10,10,std::numeric_limits<double>::infinity(),1,false,16}),
            "invalid scale or a depleted line budget returned partial geometry");
}

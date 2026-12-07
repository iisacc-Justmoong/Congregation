#include <Application/LayerSliceCommands.h>
#include <iiSharedCanvas>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
}

int main() {
    Document document; document.extent={8,8};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(1,1,0xff112233)});
    document.layers.emplace_back(StaticBitmapLayer{{"a","A"},StaticSource{"pixels"}});
    document.layers.emplace_back(StaticBitmapLayer{{"b","B"},StaticSource{"pixels"}});
    const std::vector<std::string> a{"a"}, b{"b"}, two{"a","b"};
    auto state=layer_slice_menu_state(document,a,false,true,true,8);
    require(state.create && !state.clear && state.view && next_layer_slice_identity(document,8)=="slice-1",
            "a single eligible layer was not offered the first slice identity");
    require(!layer_slice_menu_state(document,two,false,true,true,8).create &&
            !layer_slice_menu_state(document,a,true,true,true,8).create &&
            !layer_slice_menu_state(document,a,false,false,true,8).create &&
            !layer_slice_menu_state(document,a,false,true,false,8).view,
            "selection, mask, interaction or document availability was ignored");
    document.relations.slices={{"slice-1","a"}};
    state=layer_slice_menu_state(document,a,false,true,true,8);
    require(!state.create && state.clear && next_layer_slice_identity(document,8)=="slice-2" &&
            layer_slice_menu_state(document,b,false,true,true,8).create,
            "existing slice ownership or the next unique identity was ignored");
    require(!next_layer_slice_identity(document,1) &&
            !layer_slice_menu_state(document,b,false,true,true,1).create,
            "slice count authority was exceeded");
    const auto disabled=layer_slice_work_budget(0);
    require(!disabled.maximum_frames && !disabled.maximum_pixels && !disabled.maximum_slices &&
            !disabled.maximum_layout_work,"an empty session budget granted slice work");
    const auto enabled=layer_slice_work_budget(1024*1024);
    require(enabled.maximum_frames && enabled.maximum_pixels && enabled.maximum_slices && enabled.maximum_layout_work,
            "a valid session budget did not grant bounded work");
}

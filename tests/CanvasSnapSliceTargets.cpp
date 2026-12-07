#include <Canvas/SnapSliceTargets.h>
#include <iiSharedCanvas>
#include <algorithm>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document; document.extent={32,16};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xff112233)});
    for (const auto* id:{"a","b"}) document.layers.emplace_back(StaticBitmapLayer{{id,id},StaticSource{"pixels"}});
    layerProperties(document.layers[0]).transform.translationX=2;
    layerProperties(document.layers[0]).transform.translationY=2;
    layerProperties(document.layers[1]).transform.translationX=10;
    layerProperties(document.layers[1]).transform.translationY=2;
    document.relations.slices={{"slice-a","a"},{"slice-b","b"}};
    return document;
}
bool has(const std::vector<double>& values,double target) {
    return std::ranges::find(values,target)!=values.end();
}
}

int main() {
    auto document=fixture();
    const LayerSliceBudgets budget{8,1024,16,10000};
    const std::vector<std::string> none;
    const auto full=collect_snap_slice_targets({document,none,budget});
    require(full && has(full->x,2) && has(full->x,4) && has(full->x,10) && has(full->x,12) &&
            has(full->x,0) && has(full->x,32),"explicit and automatic slice edges were omitted");
    const std::vector<std::string> moving{"a"};
    const auto excluded=collect_snap_slice_targets({document,moving,budget});
    require(excluded && !has(excluded->x,2) && !has(excluded->x,4) &&
            has(excluded->x,10) && has(excluded->x,12),
            "the moving layer's slice still attracted its own gesture");
    require(!collect_snap_slice_targets({document,none,LayerSliceBudgets{0,1024,16,10000}}) &&
            !collect_snap_slice_targets({document,none,LayerSliceBudgets{8,1,16,10000}}) &&
            !collect_snap_slice_targets({document,none,LayerSliceBudgets{8,1024,16,1}}),
            "slice snap exceeded a caller-granted budget");
    auto unsupported_moving=fixture();
    layerProperties(unsupported_moving.layers[0]).appearance.blendIf=BlendIf{};
    const auto after_exclusion=collect_snap_slice_targets({unsupported_moving,moving,budget});
    require(after_exclusion && has(after_exclusion->x,10) && !has(after_exclusion->x,2),
            "an excluded moving layer prevented other slices from snapping");
    layerProperties(document.layers[1]).appearance.blendIf=BlendIf{};
    require(!collect_snap_slice_targets({document,none,budget}),
            "unsupported slice content produced a partial target set");
}

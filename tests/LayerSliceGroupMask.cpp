#include <Canvas/LayerSlicePlan.h>
#include <iiSharedCanvas>
#include <memory>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
int main() {
    Document document; document.extent={8,8};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(4,4,0xff112233)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"pixels"}});
    if (!document.relations.groups.insert({"group","Group","",LayerGroupMode::PassThrough,true}) ||
        !document.relations.groups.assign("layer","group")) throw std::runtime_error("group fixture failed");
    auto coverage=TiledMask::fromRaster({{0,0},{8,8}},{0,0},RasterMask{{2,2},{255,0,0,0}});
    if (!coverage.ok() || !document.relations.groups.setMask("group",LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}))
        throw std::runtime_error("group mask fixture failed");
    document.relations.slices={{"slice","layer"}};
    if (derive_layer_slices(document,{8,1024,8,10000}))
        throw std::runtime_error("a group-masked slice was silently given unmasked bounds");
}

#include <Canvas/Artwork.h>
#include <Canvas/ObjectMaskPlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
int main(int argc,char** argv) {
    if (argc!=2) throw std::runtime_error("isolated resources required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    if (!directory.isValid()) throw std::runtime_error("cannot reserve fixture resources");
    Document document;document.extent={2,2};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xffff0000U)});
    document.layers.emplace_back(StaticBitmapLayer{{"source","Source"},StaticSource{"pixels"}});
    document.relations.slices={{"slice","source"}};
    Artwork artwork(directory.path());
    if (!artwork.replace(document) || !artwork.select_layers({"source"},"source"))
        throw std::runtime_error("cannot prepare the document");
    const std::vector<ObjectMaskGroup> objects{{"one","One",{{2,2},{255,0,0,0}}}};
    const auto plan=plan_object_mask_groups({artwork.document(),"source",{{0,0},{2,2}},objects,4,64,{8,16384}});
    if (!plan) throw std::runtime_error("cannot prepare object-mask groups");
    const auto before=artwork.snapshot(); const auto revision=artwork.revision(),generation=artwork.history_generation();
    auto tampered=*plan; tampered.slices.clear();
    if (artwork.apply_object_mask_groups("source",revision,generation,std::move(tampered),4) ||
        artwork.snapshot()!=before || artwork.revision()!=revision)
        throw std::runtime_error("an object-mask worker changed unrelated slice ownership");
    if (!artwork.apply_object_mask_groups("source",revision,generation,*plan,4) ||
        artwork.document().relations.slices.size()!=1 || !artwork.undo() || artwork.snapshot()!=before)
        throw std::runtime_error("valid object-mask publication did not preserve slice history");
}

#include <Canvas/Artwork.h>
#include <Canvas/LayerSlicePlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
Document fixture() {
    Document document; document.extent={8,8};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xff112233)});
    document.layers.emplace_back(StaticBitmapLayer{{"a","A"},StaticSource{"pixels"}});
    document.layers.emplace_back(StaticBitmapLayer{{"b","B"},StaticSource{"pixels"}});
    return document;
}
}

int main(int argc,char** argv) try {
    require(argc==2,"isolated resource directory required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(),"cannot create isolated slice fixture");
    Artwork artwork(temporary.path());
    require(artwork.replace(fixture()) && artwork.select_layers({"a"},"a"),"cannot select the layer");
    const LayerSliceBudgets budget{16,1024,16,10000};
    const auto before=artwork.snapshot(); const auto initial_revision=artwork.revision();
    require(artwork.new_layer_based_slice("slice-a",budget),"creating a layer slice failed");
    require(artwork.document().relations.slices==std::vector<LayerBasedSlice>{{"slice-a","a"}} &&
            artwork.document().layers.size()==2 && artwork.revision()!=initial_revision,
            "slice creation changed the wrong document content");
    const auto added=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==added,
            "slice creation was not one reversible edit");
    const auto revision=artwork.revision();
    require(!artwork.new_layer_based_slice("duplicate",budget) && artwork.snapshot()==added &&
            artwork.revision()==revision,"a duplicate slice changed the document or history");
    require(artwork.clear_layer_slices() && artwork.document().relations.slices.empty() &&
            artwork.document().layers.size()==2,"clear slices removed content or retained a slice");
    const auto cleared=artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==added && artwork.redo() && artwork.snapshot()==cleared &&
            artwork.undo() && artwork.snapshot()==added,"clear slices was not one reversible edit");
    const auto saved=temporary.path()/"slices.iisc";
    require(artwork.save(saved),"cannot save sliced document");
    Artwork reopened(temporary.path());
    require(reopened.open(saved) && reopened.document().relations.slices==artwork.document().relations.slices,
            "saving and reopening discarded a layer slice");
    require(artwork.remove_layer() && artwork.document().relations.slices.empty() &&
            artwork.undo() && artwork.document().relations.slices.size()==1,
            "layer deletion did not remove and undo the corresponding slice");
    auto blank=fixture();
    std::get<RasterAsset>(blank.assets[0]).pixels=makeRasterLayer(2,2,0);
    Artwork empty(temporary.path());
    require(empty.replace(std::move(blank)) && empty.select_layers({"a"},"a"),"cannot select blank layer");
    const auto stable=empty.snapshot(); const auto stable_revision=empty.revision();
    require(!empty.new_layer_based_slice("blank",budget) && empty.snapshot()==stable &&
            empty.revision()==stable_revision,"a blank slice request changed the document");
    std::cout<<"LAYER_SLICE_INTEGRATION_OK\n";
    return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }

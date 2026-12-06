#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc;doc.extent={8,8};doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(1,1,0xffffffffU)});
    for (const auto* id:{"a","b","c"}) doc.layers.emplace_back(StaticBitmapLayer{{id,id},StaticSource{"pixels"}});
    return doc;
}
std::vector<std::string> order(const Document& doc) {
    std::vector<std::string> ids;for (const auto& layer:doc.layers) ids.push_back(layerProperties(layer).id);return ids;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"test resources directory required");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);check(temp.isValid(),"cannot create fixture directory");
    Artwork art(temp.path());check(art.replace(fixture()) && art.select_layers({"a","c"},"c"),"cannot select fixture layers");
    const auto before=art.snapshot();const auto revision=art.revision();
    check(art.group_selected_layers("group","Group"),"group edit failed");
    check(order(art.document())==std::vector<std::string>({"b","a","c"}) &&
          art.document().relations.groups.groupOf("a")=="group" && art.document().relations.groups.groupOf("c")=="group",
          "group edit did not publish the planned order and membership");
    const auto after=art.snapshot();check(art.revision()!=revision && art.undo() && art.snapshot()==before &&
          art.redo() && art.snapshot()==after,"group edit was not one reversible transaction");
    check(art.set_group_visible("group",false) && !art.document().relations.groups.find("group")->visible,
          "group visibility did not change");
    const auto hidden=art.snapshot();check(art.undo() && art.snapshot()==after && art.redo() && art.snapshot()==hidden &&
          art.undo() && art.snapshot()==after,"group visibility did not undo and redo atomically");
    const auto unchanged=art.snapshot();
    check(!art.set_group_visible("missing",false) && art.snapshot()==unchanged,
          "missing group visibility changed the document");
    const auto saved=temp.path()/"groups.iisc";check(art.save(saved),"cannot save grouped document");
    Artwork reopened(temp.path());check(reopened.open(saved) && reopened.document().relations.groups.groupOf("a")=="group",
                                       "saved group did not survive reopening");
    check(art.ungroup_layer("group") && !art.document().relations.groups.find("group") &&
          art.document().relations.groups.groupOf("a").empty(),"ungroup edit failed");
    const auto ungrouped=art.snapshot();check(art.undo() && art.snapshot()==after && art.redo() && art.snapshot()==ungrouped,
                                              "ungroup edit was not reversible");
    auto locked=fixture();locked.relations.locks.setLayer("a",LayerLock::Structure);
    Artwork protectedArt(temp.path());check(protectedArt.replace(std::move(locked)) && protectedArt.select_layers({"a","c"},"a"),
                                          "cannot create locked group fixture");
    const auto protectedBefore=protectedArt.snapshot();const auto protectedRevision=protectedArt.revision();
    check(!protectedArt.group_selected_layers("blocked","Blocked") && protectedArt.snapshot()==protectedBefore &&
          protectedArt.revision()==protectedRevision,"failed grouping changed a locked document");
    auto masked=fixture();
    const auto coverage=TiledMask::fromRaster({{0,0},{8,8}},{0,0},RasterMask{{2,2},{255,0,0,255}});
    check(coverage.ok() && masked.relations.groups.insert({"object","Object","",LayerGroupMode::PassThrough,true}) &&
          masked.relations.groups.setEmptyGroupAnchor("object","b") &&
          masked.relations.groups.setMask("object",LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
          "cannot construct an object-mask group");
    Artwork objectArt(temp.path());check(objectArt.replace(masked),"cannot open object-mask document");
    const auto objectBefore=objectArt.snapshot();
    check(objectArt.move_layer_into_group("b","object") &&
          objectArt.document().relations.groups.groupOf("b")=="object" &&
          objectArt.document().relations.groups.find("object")->mask &&
          objectArt.document().relations.groups.find("object")->emptyAboveLayerId.empty(),
          "moving a layer into its masked group did not preserve its mask");
    const auto objectAfter=objectArt.snapshot();
    check(objectArt.undo() && objectArt.snapshot()==objectBefore && objectArt.redo() &&
          objectArt.snapshot()==objectAfter,"moving into the group was not one reversible edit");
    const auto stableRevision=objectArt.revision();
    check(!objectArt.move_layer_into_group("missing","object") && objectArt.snapshot()==objectAfter &&
          objectArt.revision()==stableRevision,"a failed group move changed the document");
    std::cout<<"LAYER_GROUPING_INTEGRATION_OK\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }

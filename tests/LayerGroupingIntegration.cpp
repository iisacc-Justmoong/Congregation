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
    auto nested=fixture();
    check(nested.relations.groups.insert({"one","One","",LayerGroupMode::PassThrough,false}) &&
          nested.relations.groups.insert({"two","Two","",LayerGroupMode::PassThrough,true}) &&
          nested.relations.groups.insert({"vacant","Vacant","",LayerGroupMode::PassThrough,true}) &&
          nested.relations.groups.assign("a","one") && nested.relations.groups.assign("c","two") &&
          nested.relations.groups.setEmptyGroupAnchor("vacant","b"),"cannot prepare selected group rows");
    Artwork rowArt(temp.path());
    check(rowArt.replace(nested) && rowArt.select_layer_nodes({"one","two"},"one"),"cannot select sibling groups");
    const auto rowsBefore=rowArt.snapshot();
    check(rowArt.group_selected_layers("outer","Outer") &&
          rowArt.document().relations.groups.find("one")->parentId=="outer" &&
          rowArt.document().relations.groups.find("two")->parentId=="outer" &&
          layerGroupChildren(rowArt.document(),{})==std::vector<std::string>({"b","vacant","outer"}),
          "grouping sibling groups did not preserve their hierarchy and stack");
    const auto rowsGrouped=rowArt.snapshot();
    check(rowArt.undo() && rowArt.snapshot()==rowsBefore && rowArt.redo() && rowArt.snapshot()==rowsGrouped,
          "grouping sibling groups was not one reversible transaction");
    check(rowArt.select_layer_nodes({"one","two"},"one"),"cannot reselect nested group rows");
    const auto pixelsBefore=renderFrame(rowArt.document(),0);
    const std::vector<std::string> selectedGroups{"one","two"};
    check(pixelsBefore.ok() && rowArt.ungroup_layers(selectedGroups) &&
          !rowArt.document().relations.groups.find("one") && !rowArt.document().relations.groups.find("two") &&
          !layerProperties(*findLayer(rowArt.document(),"a")).visible &&
          layerProperties(*findLayer(rowArt.document(),"c")).visible &&
          renderFrame(rowArt.document(),0).pixels.pixels==pixelsBefore.pixels.pixels,
          "multiple ungroups did not preserve hidden-group presentation");
    const auto rowsUngrouped=rowArt.snapshot();
    check(rowArt.undo() && rowArt.snapshot()==rowsGrouped && rowArt.redo() && rowArt.snapshot()==rowsUngrouped,
          "multiple ungroups were not one reversible transaction");
    check(rowArt.select_layer_nodes({"vacant"},"vacant"),"cannot select an empty group");
    const auto nodes=rowArt.selected_layer_nodes();const auto arrangeRevision=rowArt.revision();
    auto arranged=LayerArrangementPlanner{}(rowArt.document(),nodes,LayerArrangement::Back);
    check(arranged.ok() && rowArt.apply_layer_arrangement(std::move(arranged),arrangeRevision,nodes) &&
          layerGroupChildren(rowArt.document(),{}).front()=="vacant" && rowArt.undo(),
          "an empty group did not arrange as an undoable row");
    auto protectedGroups=nested;protectedGroups.relations.locks.setGroup("two",LayerLock::Structure);
    Artwork atomicArt(temp.path());check(atomicArt.replace(std::move(protectedGroups)),"cannot prepare locked groups");
    const auto atomicBefore=atomicArt.snapshot();
    check(!atomicArt.ungroup_layers(selectedGroups) && atomicArt.snapshot()==atomicBefore,
          "a later failed ungroup must roll back all earlier groups");
    std::cout<<"LAYER_GROUPING_INTEGRATION_OK\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }

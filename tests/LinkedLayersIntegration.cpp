#include <Canvas/Artwork.h>
#include <Canvas/LayerFixedTransform.h>
#include <Application/LayerLinkCommands.h>
#include <Timeline/LayerSelection.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// Fixture state, history, and resources are owned by this test only.
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent={32,16};
    doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xffffffffU)});
    for (const auto* id : {"a","b","c"})
        doc.layers.emplace_back(StaticBitmapLayer{{id,id},StaticSource{"pixels"}});
    layerProperties(doc.layers[1]).transform.translationX=4;
    layerProperties(doc.layers[2]).transform.translationX=12;
    return doc;
}
double x(const Document& doc, const char* id) {
    const auto* layer=findLayer(doc,id); if (!layer) throw std::runtime_error("missing fixture layer");
    return layerProperties(*layer).transform.translationX;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);
    check(temp.isValid(),"cannot create linked layer fixture");
    {
        // A Shift range is measured in displayed row order, while a toggle
        // can add or remove an individual item without changing the document.
        const auto range=plan_layer_selection({{"a","b","c","d"},{"b"},"b","b","d",true,false});
        check(range && range->ids==std::vector<std::string>({"b","c","d"}) &&
              range->active=="d" && range->anchor=="b","range selection ignored its visible-row anchor");
        const auto toggle=plan_layer_selection({{"a","b","c","d"},range->ids,range->active,range->anchor,"c",false,true});
        check(toggle && toggle->ids==std::vector<std::string>({"b","d"}) && toggle->active=="d",
              "modifier selection did not remove exactly the clicked row");
        const auto invalid=plan_layer_selection({{"a","b"},{"a"},"a","a","missing",false,false});
        check(!invalid,"selection accepted a row absent from the visible list");
    }
    Artwork art(temp.path());
    check(art.replace(fixture()) && art.select_layers({"a","b"},"b"),"cannot select test layers");
    const auto before=art.snapshot(); const auto revision=art.revision();
    check(!art.select_layers({"a","missing"},"a") && !art.select_layers({"a","a"},"a") &&
          art.selected_layers()==std::vector<std::string>({"a","b"}) && art.revision()==revision,
          "invalid selection changed the current session");
    check(art.set_selected_layers_linked(true) && art.document().relations.links.connected("a","b"),
          "selected layers were not linked");
    const auto single=layer_link_menu_state(art.document(),std::vector<std::string>{"a"});
    const auto mixed=layer_link_menu_state(art.document(),std::vector<std::string>{"a","c"});
    const auto none=layer_link_menu_state(art.document(),std::vector<std::string>{});
    check(single.enabled && single.unlink && single.selectable && mixed.enabled && !mixed.unlink &&
          !none.enabled && !none.selectable, "link menu did not distinguish link, unlink, and unavailable states");
    const auto linked=art.snapshot();
    check(art.revision()!=revision && art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==linked,
          "linking was not one durable reversible document edit");
    check(art.select("a"),"cannot select one linked layer");
    const auto before_selection=art.revision();
    check(art.select_linked_layers() && art.selected_layers()==std::vector<std::string>({"a","b"}) &&
          art.selected()=="a" && art.revision()==before_selection,
          "select linked did not include its component without changing the document");
    check(art.select("a") && art.translate_selected_layers(3,0),"cannot move a linked layer");
    check(x(art.document(),"a")==3 && x(art.document(),"b")==7 && x(art.document(),"c")==12,
          "moving one linked layer did not move the complete component");
    check(art.undo() && art.snapshot()==linked,"linked movement was not atomic and reversible");
    check(art.select("a") && art.transform_fixed_layers(FixedLayerTransform::flip_horizontal,0),
          "cannot flip linked layers");
    check(x(art.document(),"a")==6 && x(art.document(),"b")==2 && x(art.document(),"c")==12,
          "fixed transform did not use the shared linked-layer bounds");
    check(art.undo() && art.snapshot()==linked,"linked transform was not reversible");
    check(art.select("a") && art.set_selected_layers_linked(false) &&
          !art.document().relations.links.connected("a","b"),"cannot unlink an active layer");
    check(art.undo() && art.document().relations.links.connected("a","b"),"unlink could not be undone");
    {
        auto document=fixture();
        document.relations.links.connect("a","b"); document.relations.links.connect("b","c");
        Artwork chain(temp.path()); check(chain.replace(std::move(document)) && chain.select("a"),"cannot create linked chain");
        const auto start=chain.snapshot(); const auto start_revision=chain.revision();
        check(chain.select_linked_layers() && chain.selected_layers()==std::vector<std::string>({"a","b","c"}),
              "transitive links were not selected together");
        check(chain.set_selected_layers_linked(true) && chain.snapshot()==start && chain.revision()==start_revision,
              "relinking an already connected component added redundant history");
    }
    {
        auto document=fixture();
        document.relations.links.connect("a","b"); document.relations.links.connect("a","c");
        Artwork star(temp.path()); check(star.replace(std::move(document)) && star.select("a"),"cannot create linked star");
        check(star.set_selected_layers_linked(false),"cannot unlink the center of a component");
        const auto remaining=star.document().relations.links.component("b");
        check(std::ranges::find(remaining,"c")!=remaining.end() &&
              std::ranges::find(remaining,"a")==remaining.end(),
              "unlinking one layer disconnected other linked layers from each other");
    }
    {
        auto document=fixture(); document.relations.links.connect("a","b");
        document.relations.locks.setLayer("b",LayerLock::Transform);
        Artwork locked(temp.path()); check(locked.replace(std::move(document)) && locked.select("a"),"cannot create lock fixture");
        const auto start=locked.snapshot(); const auto start_revision=locked.revision();
        check(!locked.translate_selected_layers(1,0) && locked.snapshot()==start && locked.revision()==start_revision,
              "a locked linked layer allowed a partial movement");
    }
    {
        auto document=fixture(); document.relations.locks.setLayer("b",LayerLock::Structure);
        Artwork locked(temp.path()); check(locked.replace(std::move(document)) && locked.select_layers({"a","b"},"a"),
                                            "cannot create link lock fixture");
        const auto start=locked.snapshot();
        check(!locked.set_selected_layers_linked(true) && locked.snapshot()==start,
              "linking bypassed a structure lock");
    }
    {
        auto document=fixture();
        check(document.relations.groups.insert({"g","Group","",LayerGroupMode::PassThrough,true}) &&
              document.relations.groups.insert({"nested","Nested","g",LayerGroupMode::PassThrough,true}) &&
              document.relations.groups.assign("a","g") && document.relations.groups.assign("b","nested"),
              "cannot create nested linked groups");
        const auto coverage=TiledMask::fromRaster({{0,0},{2,2}},{0,0},RasterMask{{2,2},{255,0,0,255}});
        check(coverage.ok() && document.relations.groups.setMask("g",LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
              "cannot prepare a group mask");
        layerProperties(document.layers[1]).visible=false;
        Artwork grouped(temp.path());
        check(grouped.replace(std::move(document)) && grouped.select_layer_nodes({"g","c"},"g") &&
              grouped.selected_layers()==std::vector<std::string>({"a","b","c"}) &&
              grouped.active_layer_node()=="g","logical group selection lost its layer projection");
        const auto before=grouped.snapshot();
        check(grouped.set_selected_layers_linked(true) && grouped.document().relations.links.connected("g","c"),
              "cannot link a group to a layer");
        const auto linked=grouped.snapshot();
        check(grouped.undo() && grouped.snapshot()==before && grouped.redo() && grouped.snapshot()==linked,
              "group linking did not create one reversible edit");
        check(grouped.select_layer_nodes({"g"},"g") && grouped.select_linked_layers(),
              "cannot select a group's linked component");
        const auto selected=grouped.selected_layer_nodes();
        check(selected.size()==2 && std::ranges::find(selected,"g")!=selected.end() &&
              std::ranges::find(selected,"c")!=selected.end(),"linked group selection missed a row");
        check(grouped.select_layer_nodes({"g"},"g") && grouped.translate_selected_layers(3,1) &&
              x(grouped.document(),"a")==3 && x(grouped.document(),"b")==7 && x(grouped.document(),"c")==15 &&
              grouped.document().relations.groups.find("g")->mask->transform.translationX==3 &&
              grouped.document().relations.groups.find("g")->mask->transform.translationY==1,
              "group movement did not include hidden descendants, linked rows and coverage");
        check(grouped.undo() && grouped.snapshot()==linked,"group movement did not undo atomically");
        check(grouped.transform_fixed_layers(FixedLayerTransform::flip_horizontal,0) &&
              grouped.document().relations.groups.find("g")->mask->transform.m11==-1 &&
              grouped.document().relations.groups.find("g")->mask->transform.translationX==14,
              "group fixed transform did not retain its mask");
        check(grouped.undo() && grouped.snapshot()==linked,"group fixed transform did not undo atomically");
        check(grouped.select_layer_nodes({"g","c"},"g") && grouped.set_selected_layer_nodes_visible(false) &&
              !grouped.document().relations.groups.find("g")->visible &&
              !layerProperties(*findLayer(grouped.document(),"c")).visible &&
              layerProperties(*findLayer(grouped.document(),"a")).visible,
              "group visibility changed descendants instead of the selected rows");
        check(grouped.undo() && grouped.snapshot()==linked,"group visibility did not undo atomically");
    }
    {
        auto document=fixture();
        check(document.relations.groups.insert({"g","Group","",LayerGroupMode::PassThrough,true}) &&
              document.relations.groups.assign("a","g") && document.relations.links.connect("g","b") &&
              document.relations.links.connect("g","c"),"cannot create ungroup link fixture");
        Artwork grouped(temp.path());check(grouped.replace(std::move(document)),"cannot open ungroup link fixture");
        const auto before=grouped.snapshot();
        check(grouped.ungroup_layer("g",false,true) && !grouped.document().relations.groups.find("g") &&
              grouped.document().relations.links.component("a").size()==3,
              "ungrouping disconnected surviving linked members");
        check(grouped.undo() && grouped.snapshot()==before,"ungrouping links did not undo");
    }
    {
        auto document=fixture();
        check(document.relations.groups.insert({"g","Group","",LayerGroupMode::PassThrough,true}) &&
              document.relations.groups.assign("a","g") && document.relations.links.connect("g","b"),
              "cannot create group lock fixture");
        document.relations.locks.setLayer("b",LayerLock::Transform);
        Artwork locked(temp.path());check(locked.replace(std::move(document)) && locked.select_layer_nodes({"g"},"g"),
                                          "cannot select the locked linked group");
        const auto before=locked.snapshot();
        check(!locked.translate_selected_layers(1,0) && locked.snapshot()==before,
              "a linked locked layer permitted a partial group move");
    }
    std::cout << "LINKED_LAYERS_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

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
    std::cout << "LINKED_LAYERS_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/LayerSlicePlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void drag(CanvasView& view,double x0,double y0,double x1,double y1,bool control=false) {
    using K=ii::gui::WidgetInputKind;
    for (const auto& input:{ii::gui::WidgetInput{.kind=K::pointer_down,.x=x0,.y=y0,.control=control,.buttons=1},
                           ii::gui::WidgetInput{.kind=K::pointer_move,.x=x1,.y=y1,.control=control,.buttons=1},
                           ii::gui::WidgetInput{.kind=K::pointer_up,.x=x1,.y=y1,.control=control}})
        require(view.input(input).has_value(),"cannot deliver a headless canvas gesture");
}
}

int main(int argc,char** argv) try {
    require(argc==2,"isolated resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(),"cannot reserve slice snap resources");
    Artwork artwork(directory.path());
    require(artwork.create(96,96) && artwork.import_pixels(makeRasterLayer(8,8,0xff334455),"target",40,40),
            "cannot create the target layer");
    const LayerSliceBudgets budget{16,4096,16,10000};
    require(artwork.new_layer_based_slice("target-slice",budget) &&
            artwork.import_pixels(makeRasterLayer(8,8,0xff667788),"moving",10,10) &&
            artwork.new_layer_based_slice("moving-slice",budget),"cannot create slice targets");
    const auto moving=artwork.selected();
    CanvasView view(artwork);view.tool="select";
    view.snap_settings={.enabled=true,.document_bounds=false,.slices=true};
    const auto x=[&]{return layerProperties(*findLayer(artwork.document(),moving)).transform.translationX;};
    drag(view,12,12,40,12);
    require(x()==40,"the moving layer did not snap to another layer's slice");
    require(artwork.undo(),"cannot undo the snapped move");
    drag(view,12,12,15,12);
    require(x()==13 && artwork.undo(),"the moving layer snapped back to its own slice");
    drag(view,12,12,40,12,true);
    require(x()==38 && artwork.undo(),"the modifier did not bypass slice snapping");
    std::string error;view.error=[&](std::string value){error=std::move(value);};
    using K=ii::gui::WidgetInputKind;
    require(view.input({.kind=K::pointer_down,.x=12,.y=12,.buttons=1}).has_value() &&
            artwork.clear_layer_slices(),"cannot prepare a stale slice gesture");
    const auto stale=artwork.snapshot();const auto revision=artwork.revision();
    require(view.input({.kind=K::pointer_up,.x=40,.y=12}).has_value() && !error.empty() &&
            artwork.snapshot()==stale && artwork.revision()==revision,
            "a stale slice snapshot was used to commit a gesture");
    std::cout<<"CANVAS_SLICE_SNAP_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

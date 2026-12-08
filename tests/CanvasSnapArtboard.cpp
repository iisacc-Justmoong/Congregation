#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/LayerContentBounds.h>
#include <Canvas/SnapLayerTargets.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

// The target extends beyond its board; only its visible four-pixel width must
// attract another layer. All artwork and the board are owned by the document.
Document fixture() {
    Document document;document.extent={64,64};document.timeline.frameCount=1;
    document.artboards.push_back({"board","Board",{{10,10},{20,20}},0,true});
    document.assets.emplace_back(RasterAsset{"target-pixels",makeRasterLayer(8,8,0xff112233U)});
    document.assets.emplace_back(RasterAsset{"moving-pixels",makeRasterLayer(2,2,0xffabcdefU)});
    LayerProperties target{"target","Target"};target.artboardId="board";
    target.transform.translationX=16;target.transform.translationY=3;
    LayerProperties moving{"moving","Moving"};moving.transform.translationX=5;moving.transform.translationY=15;
    document.layers.emplace_back(StaticBitmapLayer{std::move(target),StaticSource{"target-pixels"}});
    document.layers.emplace_back(StaticBitmapLayer{std::move(moving),StaticSource{"moving-pixels"}});
    return document;
}

void bounds_contract() {
    auto document=fixture();const std::vector<std::string> excluded{"moving"};
    require(validate(document).ok(),"Invalid artboard snap fixture");
    require(!collect_snap_layer_targets({document,0,excluded,1024,16}),
            "The original geometry-only contract unexpectedly changed");
    auto targets=collect_snap_layer_targets({document,0,excluded,1024,16,measure_artboard_snap_content});
    require(targets && targets->x==std::vector<double>({26,30}) &&
            targets->y==std::vector<double>({13,21}),"Clipped artboard content has incorrect targets");
    require(!collect_snap_layer_targets({document,0,excluded,399,16,measure_artboard_snap_content}),
            "Artboard rendering ignored the shared pixel budget");
    document.artboards[0].visible=false;
    targets=collect_snap_layer_targets({document,0,excluded,1024,16,measure_artboard_snap_content});
    require(targets && targets->x.empty() && targets->y.empty(),"A hidden board produced snap targets");
    document.artboards[0].visible=true;
    auto& target=layerProperties(document.layers[0]);target.transform.translationX=30;
    targets=collect_snap_layer_targets({document,0,excluded,1024,16,measure_artboard_snap_content});
    require(targets && targets->x.empty(),"Content outside the artboard produced snap targets");

    auto rotated=fixture();rotated.artboards[0].region={{30,10},{20,10}};
    rotated.artboards[0].geometry=ArtboardGeometry{{10,20},{0,1,-1,0,50,10}};
    auto& transform=layerProperties(rotated.layers[0]).transform;
    transform.translationX=6;transform.translationY=5;
    require(validate(rotated).ok(),"Invalid transformed artboard fixture");
    targets=collect_snap_layer_targets({rotated,0,excluded,1024,16,measure_artboard_snap_content});
    require(targets && targets->x==std::vector<double>({37,45}) &&
            targets->y==std::vector<double>({16,20}),"Transformed board clipping lost its world coordinates");

    auto masked=fixture();require(masked.relations.groups.insert({"group","Group"}) &&
        masked.relations.groups.assign("target","group"),"Cannot build the grouped target");
    auto* group=masked.relations.groups.find("group");require(group!=nullptr,"Missing test group");
    LayerGroupAppearance appearance;appearance.opacity=.5;
    require(masked.relations.groups.setAppearance("group",appearance),"Cannot set grouped appearance");
    require(!collect_snap_layer_targets({masked,0,excluded,1024,16,measure_artboard_snap_content}),
            "A group-dependent target was silently approximated");
}

void drag(CanvasView& view,double x0,double y0,double x1,double y1) {
    using K=ii::gui::WidgetInputKind;
    for (const auto& input:{ii::gui::WidgetInput{.kind=K::pointer_down,.x=x0,.y=y0,.buttons=1},
                            ii::gui::WidgetInput{.kind=K::pointer_move,.x=x1,.y=y1,.buttons=1},
                            ii::gui::WidgetInput{.kind=K::pointer_up,.x=x1,.y=y1}})
        require(view.input(input).has_value(),"Cannot deliver the snap test gesture");
}

void canvas_contract(const std::filesystem::path& root) {
    Artwork artwork(root);require(artwork.replace(fixture()) && artwork.select("moving"),
                                  "Cannot create the artboard snap document");
    CanvasView view(artwork);view.tool="select";
    view.snap_settings={.enabled=true,.document_bounds=false,.layers=true};
    drag(view,6,16,24,16);
    const auto* moving=findLayer(artwork.document(),"moving");
    require(moving && layerProperties(*moving).transform.translationX==24,
            "The canvas did not snap the moving edge to clipped artboard content");
    require(artwork.undo() && layerProperties(*findLayer(artwork.document(),"moving")).transform.translationX==5,
            "The snapped movement did not remain one undoable edit");
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork artwork(std::filesystem::path{argv[2]});
        require(artwork.replace(fixture()) && artwork.save(std::filesystem::path{argv[3]}),
                "Cannot save the artboard snap fixture");
        return 0;
    }
    require(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(),"Cannot allocate the artboard snap fixture");
    bounds_contract();canvas_contract(temporary.path());
    std::cout<<"CANVAS_SNAP_ARTBOARD_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

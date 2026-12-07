#include <Canvas/Artwork.h>
#include <Canvas/LayerFixedTransform.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const std::string& message) {if (!value) throw std::runtime_error(message);}
Document fixture(bool work_path=false) {
    Document d;d.extent={8,8};
    d.assets.emplace_back(RasterAsset{"paint",makeRasterLayer(8,8,0xffff0000U)});
    d.layers.emplace_back(StaticBitmapLayer{{"child","Child"},StaticSource{"paint"}});
    require(d.relations.groups.insert({"group","Group","",LayerGroupMode::PassThrough,true}) &&
            d.relations.groups.assign("child","group"),"prepare group");
    if (work_path) {
        VectorPath path;path.fill=SolidPaint{0xffffffffU};
        path.commands={MoveTo{{0,0}},LineTo{{4,0}},LineTo{{4,8}},LineTo{{0,8}},ClosePath{}};
        d.assets.emplace_back(VectorAsset{"path",{8,8},{path}});d.workPathAssetId="path";
    }
    return d;
}
unsigned coverage(const Artwork& art,int x,int y) {
    const auto* g=art.document().relations.groups.find("group");
    require(g && g->mask && g->mask->coverage,"group raster mask is missing");
    const auto v=unsigned(g->mask->coverage->coverage(x,y));return g->mask->inverted ? 255-v : v;
}
void paint(const std::filesystem::path& root) {
    Artwork art(root);require(art.replace(fixture()) && art.select_layer_nodes({"group"},"group") &&
        art.create_layer_mask(0,LayerMaskInitialization::reveal_all) && art.group_mask_selected(),"select group mask");
    const auto before=art.snapshot();const auto child=findRasterAsset(art.document(),"paint")->pixels.pixels;
    BitmapBrush brush;brush.argb=0xff000000U;brush.size=4;brush.hardness=1;
    require(art.begin({3.5,3.5},1,brush),"begin group mask stroke: "+art.error());
    require(coverage(art,3,3)<255 && art.stroke_active(),"group stroke preview");
    require(art.end({3.5,3.5},1),"finish group mask stroke: "+art.error());
    const auto after=art.snapshot();
    require(coverage(art,3,3)<255 && findRasterAsset(art.document(),"paint")->pixels.pixels==child,
        "group painting changed the child raster");
    require(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,"group stroke undo/redo");
    require(art.begin({1.5,1.5},1,brush),"begin canceled stroke");art.cancel();
    require(art.snapshot()==after && !art.stroke_active(),"canceled stroke changed the document");
    const auto transform_before=art.snapshot();
    require(art.transform_fixed_active_target(FixedLayerTransform::flip_horizontal,0),"group mask flip: "+art.error());
    require(layerProperties(*findLayer(art.document(),"child")).transform.m11==1 &&
        art.document().relations.groups.find("group")->mask->transform.m11==-1,"mask flip changed child transform");
    require(art.undo() && art.snapshot()==transform_before,"mask flip undo");
}
void soft_and_transformed(const std::filesystem::path& root) {
    Artwork art(root);require(art.replace(fixture()) && art.select_layer_nodes({"group"},"group") &&
        art.create_layer_mask(0,LayerMaskInitialization::reveal_all),"prepare transformed group mask");
    require(art.select_layer_nodes({"group"},"group") && art.translate_selected_layers(2,0) &&
        art.select_layer_mask("group"),"move group and reselect mask");
    RasterMask selection{{8,8},std::vector<std::uint8_t>(64,0)};selection.alpha[3*8+5]=128;
    require(art.apply_selection_mask(std::move(selection)),"prepare soft document selection");
    BitmapBrush brush;brush.argb=0xff000000U;brush.size=4;brush.hardness=1;
    require(art.begin({5.5,3.5},1,brush) && art.end({5.5,3.5},1),"paint transformed soft mask: "+art.error());
    require(coverage(art,3,3)>0 && coverage(art,3,3)<255 && coverage(art,4,3)==255,
        "transformed group mask ignored the partial document selection");
}
void vector(const std::filesystem::path& root) {
    Artwork art(root);require(art.replace(fixture(true)) && art.select_layer_nodes({"group"},"group"),"prepare vector target");
    require(art.create_vector_mask_from_work_path("group-vector"),"copy work path: "+art.error());
    const auto* g=art.document().relations.groups.find("group");
    require(g && g->vectorMask && g->vectorMask->assetId=="group-vector" && art.document().workPathAssetId=="path", "vector ownership");
    auto frame=renderFrame(art.document(),0);
    require(frame.ok() && (frame.pixels.pixels[2*8+1]>>24)==255 && (frame.pixels.pixels[2*8+6]>>24)==0,"vector group compositing");
    const auto before=art.snapshot();
    require(art.rasterize_selected_vector_masks(),"rasterize group vector mask: "+art.error());
    const auto* raster=art.document().relations.groups.find("group");
    require(raster && raster->mask && !raster->vectorMask && !findAsset(art.document(),"group-vector") &&
            art.group_mask_selected(),"group vector rasterization ownership");
    const auto converted=renderFrame(art.document(),0);
    require(converted.ok() && converted.pixels.pixels==frame.pixels.pixels,"rasterization changed the composite");
    const auto after=art.snapshot();require(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
        "group vector rasterization undo/redo");
    const auto path=root/"group-vector-mask.iisc";require(art.save(path),"save group mask");
    Artwork reopened(root);require(reopened.open(path),"reopen group mask");
    require(renderFrame(reopened.document(),0).pixels.pixels==converted.pixels.pixels,"saved group mask composite");
}
}
int main(int argc,char** argv) try {
    require(argc==2,"resource directory is required");iiFileProvider::native::TemporaryDirectory root(argv[1]);
    require(root.isValid(),"cannot create test directory");paint(root.path());soft_and_transformed(root.path());vector(root.path());
    std::cout<<"GROUP_MASK_OPERATIONS_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

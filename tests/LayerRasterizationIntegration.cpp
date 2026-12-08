#include <Canvas/Artwork.h>
#include <Document/LinkedAssetResolver.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace fs=std::filesystem;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
VectorAsset rectangle() {
    VectorPath path;path.commands={MoveTo{{1,1}},LineTo{{3,1}},LineTo{{3,3}},LineTo{{1,3}},ClosePath{}};
    path.fill=SolidPaint{0xff3060a0};return {"shape-source",{4,4},{std::move(path)}};
}
Document fixture() {
    Document child;child.extent={2,2};child.assets.emplace_back(RasterAsset{"child-pixels",makeRasterLayer(2,2,0xff00ff00)});
    child.layers.emplace_back(StaticBitmapLayer{{"child","Child"},StaticSource{"child-pixels"}});
    auto embedded=LinkedAssetResolver::copy("embedded",child,0);require(embedded.ok(),"Cannot create the embedded fixture");
    Document document;document.extent={8,8};document.assets.emplace_back(rectangle());
    FillLayerContent fill;fill.id="fill-source";fill.extent={8,8};fill.color=0xff601020;
    document.assets.emplace_back(fill);document.assets.emplace_back(std::move(embedded.asset));
    document.assets.emplace_back(RasterAsset{"plain",makeRasterLayer(1,1,0)});
    document.layers.emplace_back(StaticBitmapLayer{{"fill","Fill"},StaticSource{"fill-source"}});
    document.layers.emplace_back(StaticVectorLayer{{"shape","Shape"},StaticSource{"shape-source"}});
    StaticBitmapLayer placed{{"linked","Embedded"},StaticSource{"embedded"}};
    placed.properties.transform.translationX=4;document.layers.emplace_back(std::move(placed));
    document.layers.emplace_back(StaticBitmapLayer{{"bitmap","Bitmap"},StaticSource{"plain"}});
    return document;
}
void write_fixture(const fs::path& path) {
    Document document;document.extent={64,32};
    RasterLayer pixels{64,32,{}};pixels.pixels.resize(64*32);
    for (int y=0;y<32;++y) for (int x=0;x<64;++x) pixels.pixels[y*64+x]=x<32 ? 0xff00ff00U : 0xffff0000U;
    document.assets.emplace_back(RasterAsset{"pixels",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"raster","Raster"},StaticSource{"pixels"}});
    const auto bytes=encodeIisc(document);require(bytes.ok(),"Cannot encode agent fixture");
    iiFileProvider::native::File::create(path,std::string_view(reinterpret_cast<const char*>(bytes.bytes.data()),bytes.bytes.size()));
}
bool is_raster(const Document& document,const std::string& id) {
    const auto* layer=findLayer(document,id);const auto* source=layer ? staticLayerSource(*layer) : nullptr;
    return source && findRasterAsset(document,source->assetId);
}
}
int main(int argc,char** argv) try {
    if (argc==3 && std::string_view(argv[1])=="--fixture") {write_fixture(argv[2]);return 0;}
    if (argc==3 && std::string_view(argv[1])=="--reverse-fixture") {
        const auto encoded=encodeIisc(fixture());require(encoded.ok(),"Cannot encode the reverse fixture");
        iiFileProvider::native::File::create(argv[2],std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()),encoded.bytes.size()));
        return 0;
    }
    require(argc==2,"An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(fs::path{argv[1]});require(temporary.isValid(),"Cannot create test resources");

    Artwork selected(temporary.path());require(selected.replace(fixture()) && selected.select_layers({"fill","shape"},"shape"),"Cannot prepare selected layers");
    const auto before=selected.snapshot();const auto visual=renderFrame(selected.document(),0);
    require(visual.ok() && selected.rasterize_layer_content(LayerRasterizationMode::selected,0),"Cannot rasterize the mixed selection");
    require(is_raster(selected.document(),"fill") && is_raster(selected.document(),"shape") &&
            std::holds_alternative<LinkedCanvasAsset>(*findAsset(selected.document(),"embedded")),
            "Selected rasterization changed another layer or failed to replace content");
    const auto after=renderFrame(selected.document(),0);
    require(after.ok() && after.pixels.pixels==visual.pixels.pixels,"Selected rasterization changed visible pixels");
    const auto selected_after=selected.snapshot();
    require(selected.undo() && selected.snapshot()==before && selected.redo() && selected.snapshot()==selected_after,
            "The mixed selection was not one undoable transaction");

    Artwork all(temporary.path());require(all.replace(fixture()) && all.select("bitmap"),"Cannot prepare all layers");
    const auto all_before=all.snapshot();const auto all_visual=renderFrame(all.document(),0);
    require(all.rasterize_layer_content(LayerRasterizationMode::all,0),"Cannot rasterize all supported layers");
    require(is_raster(all.document(),"shape") && is_raster(all.document(),"fill") && is_raster(all.document(),"linked") &&
            findRasterAsset(all.document(),"plain"),"All Layers did not preserve the existing bitmap or rasterize its peers");
    const auto all_after=renderFrame(all.document(),0);
    require(all_after.ok() && all_visual.ok() && all_after.pixels.pixels==all_visual.pixels.pixels,
            "All Layers changed the rendered document");
    require(all.undo() && all.snapshot()==all_before,"All Layers did not undo atomically");

    Artwork fill(temporary.path());require(fill.replace(fixture()) && fill.select("shape"),"Cannot prepare the shape fill");
    const auto fill_before=renderFrame(fill.document(),0);
    require(fill.rasterize_layer_content(LayerRasterizationMode::fill_content,0),"Cannot rasterize a uniform shape fill");
    const auto* layer=findLayer(fill.document(),"shape");
    require(layer && is_raster(fill.document(),"shape") && layerProperties(*layer).appearance.vectorMask &&
            layerProperties(*layer).appearance.vectorMask->assetId=="shape-source" && findVectorAsset(fill.document(),"shape-source"),
            "Fill Content did not keep the editable vector mask");
    const auto fill_after=renderFrame(fill.document(),0);
    require(fill_before.ok() && fill_after.ok() && fill_before.pixels.pixels==fill_after.pixels.pixels,
            "Fill Content changed the original shape appearance");

    Document child;child.extent={2,2};child.canvasMode=CanvasMode::Infinite;
    child.infiniteCanvas.origin={-1,-1};child.infiniteCanvas.chunkSize=32;
    auto chunk=makeRasterLayer(32,32,0);chunk.pixels[31*32+31]=0xff667788;
    child.assets.emplace_back(ChunkedRasterAsset{"chunk",{{-1,-1,std::move(chunk)}}});
    child.layers.emplace_back(StaticBitmapLayer{{"child","Child"},StaticSource{"chunk"}});
    auto embedded=LinkedAssetResolver::copy("offset-child",child,0);require(embedded.ok(),"Cannot encode the offset child");
    Document parent;parent.extent={4,4};parent.assets.emplace_back(std::move(embedded.asset));
    parent.assets.emplace_back(RasterAsset{"coverage",makeRasterLayer(2,2,0xffffffff)});
    StaticBitmapLayer offset{{"offset","Offset"},StaticSource{"offset-child"}};
    offset.properties.transform.translationX=1;offset.properties.transform.translationY=1;
    LayerMask mask;mask.assetId="coverage";mask.channel=MaskChannel::Alpha;mask.outsideCoverage=0;
    mask.transform.translationX=-1;mask.transform.translationY=-1;offset.properties.appearance.rasterMask=mask;
    parent.layers.emplace_back(std::move(offset));
    Artwork smart(temporary.path());require(smart.replace(std::move(parent)) && smart.select("offset"),"Cannot prepare the embedded origin");
    const auto smart_before=renderFrame(smart.document(),0);
    require(smart.rasterize_layer_content(LayerRasterizationMode::smart_object,0),"Cannot rasterize the embedded origin");
    const auto smart_after=renderFrame(smart.document(),0);
    require(smart_before.ok() && smart_after.ok() && smart_before.pixels.pixels==smart_after.pixels.pixels &&
            smart_before.pixels.pixels[0]==0xff667788,"Rasterizing an embedded origin moved its pixels or linked mask");

    auto locked=fixture();require(locked.relations.locks.setLayer("shape",LayerLock::All),"Cannot lock the fixture");
    Artwork rejected(temporary.path());require(rejected.replace(std::move(locked)) && rejected.select("fill"),"Cannot prepare locked layers");
    const auto locked_before=rejected.snapshot();
    require(!rejected.rasterize_layer_content(LayerRasterizationMode::all,0) && rejected.snapshot()==locked_before,
            "A locked layer caused a partial document edit");
    const std::vector<std::string> shape{"shape"};
    require(!prepare_layer_rasterization({fixture(),shape,0,LayerRasterizationMode::selected,1,1024,8,8,1000}),
            "A request exceeded its rasterization budget");
    return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

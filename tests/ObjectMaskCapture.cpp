#include <Canvas/ObjectMaskCapture.h>
#include <iiSharedCanvas>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent={2,2};
    doc.assets.emplace_back(RasterAsset{"under",makeRasterLayer(2,2,0xff0000ffU)});
    doc.assets.emplace_back(RasterAsset{"paint",makeRasterLayer(2,2,0x80ff0000U)});
    doc.layers.emplace_back(StaticBitmapLayer{{"bottom","Bottom"},StaticSource{"under"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"top","Top"},StaticSource{"paint"}});
    layerProperties(doc.layers.back()).opacity=.5;
    check(doc.relations.groups.insert({"parent","Parent","",LayerGroupMode::PassThrough,true}) &&
          doc.relations.groups.assign("top","parent"),"prepare a source group");
    const auto mask=TiledMask::fromRaster({{0,0},{2,2}}, {0,0}, RasterMask{{2,2},{255,0,128,255}});
    check(mask.ok() && doc.relations.groups.setMask("parent",LayerGroupMask{std::make_shared<TiledMask>(mask.mask)}),
          "prepare group coverage");
    return doc;
}
}
int main() try {
    const auto document=fixture(); const auto before=encodeIisc(document);
    const ObjectMaskCaptureRequest request{document,"top",0,{{0,0},{2,2}},100,100};
    const auto captured=capture_object_mask_source(request);
    check(captured && captured->image.width==2 && captured->image.height==2 && captured->image.rgba.size()==16,
          "capture the requested single-layer region");
    const auto& p=captured->image.rgba;
    check(p[0]==255 && p[1]==0 && p[2]==0 && std::abs(int(p[3])-64)<=1 && p[7]==0 &&
          std::abs(int(p[11])-32)<=1 && std::abs(int(p[15])-64)<=1,
          "capture must exclude other layers and preserve source and inherited transparency");
    check(before.ok() && encodeIisc(document).bytes==before.bytes,"capture changed its borrowed document");
    auto missing=request;missing.layer_id="missing";
    check(!capture_object_mask_source(missing),"reject a missing source layer");
    auto bad_frame=request;bad_frame.frame=1;
    check(!capture_object_mask_source(bad_frame),"reject a missing frame");
    auto too_large=request;too_large.maximum_pixels=3;
    check(!capture_object_mask_source(too_large),"enforce the image budget");
    auto clipped=document;layerProperties(clipped.layers.back()).appearance.clippedToBelow=true;
    check(!capture_object_mask_source({clipped,"top",0,{{0,0},{2,2}},100,100}),
          "reject a layer that requires a separate clipping base");
    auto hidden=document;check(hidden.relations.groups.setVisible("parent",false),"hide source parent");
    check(!capture_object_mask_source({hidden,"top",0,{{0,0},{2,2}},100,100}),
          "reject a source hidden by its parent group");
    std::cout<<"OBJECT_MASK_CAPTURE_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

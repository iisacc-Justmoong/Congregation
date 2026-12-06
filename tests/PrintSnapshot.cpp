#include <Print/PrintSnapshot.h>
#include <iostream>
#include <stdexcept>
#include <variant>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    Document document;document.extent={4,2};auto pixels=makeRasterLayer(4,2,0xff336699U);
    document.assets.emplace_back(RasterAsset{"image",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Print"},StaticSource{"image"}});
    const auto original=encodeIisc(document);check(original.ok(),"Cannot encode snapshot fixture");
    PrintSnapshotRequest request{document,0,{{0,0},{4,2}},8,1024*1024};
    const auto snapshot=prepare_print_snapshot(request);
    check(snapshot && snapshot->frame==0 && snapshot->region.extent==CanvasExtent{4,2},"Cannot create a bounded print snapshot");
    check(encodeIisc(document).bytes==original.bytes,"Snapshot preparation changed the document");
    std::get<RasterAsset>(document.assets.front()).pixels.pixels[0]=0xff000000U;
    check(std::get<RasterAsset>(snapshot->document.assets.front()).pixels.pixels[0]==0xff336699U,
          "A print snapshot retained mutable document pixels");
    { auto invalid=request;invalid.frame=1;check(!prepare_print_snapshot(invalid),"An invalid frame was accepted"); }
    { auto invalid=request;invalid.region.origin.x=-1;check(!prepare_print_snapshot(invalid),"An out-of-canvas region was accepted"); }
    { auto invalid=request;invalid.maximum_pixels=7;check(!prepare_print_snapshot(invalid),"The render budget was ignored"); }
    { auto invalid=request;invalid.maximum_snapshot_bytes=1;check(!prepare_print_snapshot(invalid),"The snapshot budget was ignored"); }
    std::cout << "PRINT_SNAPSHOT_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }

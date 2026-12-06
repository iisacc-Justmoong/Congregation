#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
Document fixture() {
    Document document;document.extent={9,9};document.timeline.frameCount=2;
    auto pixels=makeRasterLayer(9,9,0x00112233U);
    for (std::size_t y=1;y<8;++y) for (std::size_t x=1;x<8;++x)
        pixels.pixels[y*9+x]=(x==1 ? 0x80ff0000U : 0xffff0000U);
    for (std::size_t y=3;y<6;++y) for (std::size_t x=3;x<6;++x)
        pixels.pixels[y*9+x]=0xff00ff00U;
    document.assets.emplace_back(RasterAsset{"shared",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"other","Other"},StaticSource{"shared"}});
    document.layers.emplace_back(StaticBitmapLayer{{"paint","Paint"},StaticSource{"shared"}});
    return document;
}
const RasterLayer& pixels(const Artwork& art,const char* id,FrameIndex frame) {
    const auto* layer=findLayer(art.document(),id);
    const auto* asset=layer ? resolveAssetAt(art.document(),*layer,frame) : nullptr;
    const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!raster) throw std::runtime_error("Missing fixture pixels");return raster->pixels;
}
unsigned channel(std::uint32_t value,unsigned shift) {return (value>>shift)&255U;}
// The explicit paths belong to the test caller. These helpers create and
// inspect a native fixture without opening an application or changing inputs.
void write_fixture(const std::filesystem::path& output) {
    const auto encoded=encodeIisc(fixture());check(encoded.ok(),"Cannot encode the agent fixture");
    iiFileProvider::native::File::create(output,
        std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()),encoded.bytes.size()));
}
void inspect_fixture(const std::filesystem::path& input,bool changed) {
    const auto bytes=iiFileProvider::native::File::read(input);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    check(decoded.ok(),"Cannot read the agent fixture");
    const auto* layer=findLayer(decoded.document,"paint");
    const auto* asset=layer ? resolveAssetAt(decoded.document,*layer,0) : nullptr;
    const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    check(raster && raster->pixels.pixels[3*9+1]==(changed ? 0x8000ff00U : 0x80ff0000U),
          "The agent fixture contains unexpected edge pixels");
}
}
int main(int argc,char** argv) try {
    if (argc==3 && std::string_view(argv[1])=="--fixture") {write_fixture(argv[2]);return 0;}
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const std::string_view kind(argv[3]);check(kind=="changed" || kind=="original","Unknown inspection");
        inspect_fixture(argv[2],kind=="changed");return 0;
    }
    check(argc==2,"A resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);check(directory.isValid(),"Cannot create test resources");
    Artwork art(directory.path());std::vector<std::uint8_t> coverage(81,255);
    coverage[4*9+1]=128;coverage[4*9+2]=0;
    check(art.replace(fixture()) && art.select("paint") && art.apply_selection_mask(RasterMask{{9,9},coverage}),
          "Cannot create the selected fringe fixture");
    const auto before=art.snapshot();const auto original=pixels(art,"paint",0).pixels;
    const auto selection=art.selection_mask_handle();
    check(art.defringe_layer(2,0),"A valid defringe request failed");
    const auto& filtered=pixels(art,"paint",0).pixels;
    check(filtered[3*9+1]==0x8000ff00U && channel(filtered[4*9+1],24)==128 &&
          channel(filtered[4*9+1],16)>0 && channel(filtered[4*9+1],8)>0 && filtered[4*9+2]==original[4*9+2],
          "Defringe did not respect its width, alpha and selection coverage");
    check(filtered[0]==original[0] && pixels(art,"other",0).pixels==original &&
          pixels(art,"paint",1).pixels==original && art.selection_mask_handle()==selection,
          "Defringe modified hidden pixels, shared assets, another frame or the selection");
    const auto after=art.snapshot();
    check(after!=before && art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after && art.undo(),
          "Defringe must be one undoable edit");
    check(!art.defringe_layer(0,0) && !art.defringe_layer(256,0) && !art.defringe_layer(2,2) &&
          art.snapshot()==before && art.can_redo(),"Invalid input changed document or redo history");
    auto locked=fixture();locked.relations.locks.setLayer("paint",LayerLock::Pixels);
    Artwork protected_art(directory.path());check(protected_art.replace(std::move(locked)) && protected_art.select("paint"),"Cannot create a locked fixture");
    const auto locked_before=protected_art.snapshot();
    check(!protected_art.defringe_layer(2,0) && protected_art.snapshot()==locked_before,"Defringe ignored a pixel lock");
    std::cout<<"DEFRINGE_ARTWORK_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

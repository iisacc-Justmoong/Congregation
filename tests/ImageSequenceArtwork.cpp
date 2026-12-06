#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
constexpr std::uint32_t red=0x80ff0000U,green=0xff00ff00U,blue=0xff0000ffU;
// Write test-owned PNG bytes through the SDK; no app, window or user file is used.
void image(const std::filesystem::path& path,std::uint32_t color,int width=2) {
    BitmapExportOptions options; options.format="png";
    const auto encoded=encodeBitmap(makeRasterLayer(width,2,color),options);
    check(encoded.ok(),"Cannot encode an image fixture");
    std::ofstream stream(path,std::ios::binary);stream.write(reinterpret_cast<const char*>(encoded.bytes.data()),std::streamsize(encoded.bytes.size()));
    check(bool(stream),"Cannot write an image fixture");
}
void images(const std::filesystem::path& directory) {
    image(directory/"frame1.png",red);image(directory/"frame2.png",green);image(directory/"frame10.PNG",blue);
}
// Inspect document-owned frame contents independently of the selection API.
void inspect(const Document& document) {
    const auto& layer=document.layers.back();
    const auto* dynamic=std::get_if<DynamicBitmapLayer>(&layer);
    check(dynamic && dynamic->properties.frameRange==LayerFrameRange{2,4},"Sequence exposure differs");
    check(document.timeline.frameCount>=5 && resolveAssetAt(document,layer,1)==nullptr &&
          resolveAssetAt(document,layer,5)==nullptr,"Sequence leaks outside its frame range");
    std::array<std::uint32_t,3> expected{red,green,blue};
    for (FrameIndex i=0;i<expected.size();++i) {
        const auto* asset=resolveAssetAt(document,layer,FrameIndex(2+i));
        const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
        check(raster && raster->pixels.pixels[0]==expected[i],"Sequence pixel, alpha or ordering differs");
    }
}
void inspect_file(const std::filesystem::path& path) {
    const auto bytes=iiFileProvider::native::File::read(path);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    check(decoded.ok(),"Cannot reopen image sequence");inspect(decoded.document);
}
}
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        const std::filesystem::path dir=argv[2];images(dir);
        Artwork art(dir);check(art.create(4,4) && art.timing(25,3) && art.save(argv[3]),"Cannot prepare sequence fixture");return 0;
    }
    if (argc==3 && std::string_view(argv[1])=="--inspect") {inspect_file(argv[2]);return 0;}
    check(argc==2,"A private resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]);check(tmp.isValid(),"Cannot allocate resources");images(tmp.path());
    const auto one=tmp.path()/"frame1.png",two=tmp.path()/"frame2.png",ten=tmp.path()/"frame10.PNG";
    Artwork art(tmp.path());check(art.create(4,4) && art.timing(25,3),"Cannot prepare a canvas");
    const auto before=art.snapshot();const auto selection=art.selected();std::string warning;
    if (!art.import_image_sequence({ten,two,one},0,0,2,&warning)) throw std::runtime_error(art.error());
    inspect(art.document());const auto after=art.snapshot();
    const auto id=art.selected();
    FloodOptions direct;direct.current_layer=true;direct.target_current=true;
    check(art.fill_at({1,1},blue,2,direct),"Cannot edit an imported frame");
    const auto* edited=findLayer(art.document(),id);
    const auto* retained=edited ? resolveAssetAt(art.document(),*edited,3) : nullptr;
    const auto* retained_raster=retained ? std::get_if<RasterAsset>(retained) : nullptr;
    check(retained_raster && retained_raster->pixels.pixels[0]==green,
          "Editing one imported frame changed its neighbor");
    check(art.undo() && art.snapshot()==after,"Undo did not restore the imported frame");
    check(art.undo() && art.snapshot()==before && art.selected()==selection && art.redo() && art.snapshot()==after,
          "Sequence creation is not one undoable edit");
    const auto output=tmp.path()/"sequence.iisc";check(art.save_copy(output,SaveCopyFormat::native),"Cannot save sequence");inspect_file(output);
    check(art.undo() && art.can_redo(),"Cannot prepare failure state");const auto revision=art.revision();
    image(tmp.path()/"wrong.png",red,3);
    { std::ofstream corrupt(tmp.path()/"broken.png",std::ios::binary);corrupt<<"not an image"; }
    const auto rejected=[&](const auto& paths,double x,FrameIndex frame) {
        check(!art.import_image_sequence(paths,x,0,frame) && art.snapshot()==before && art.revision()==revision && art.can_redo(),
              "A failed sequence changed the document or redo history");
    };
    rejected(std::vector<std::filesystem::path>{one,tmp.path()/"wrong.png"},0,2);
    rejected(std::vector<std::filesystem::path>{one,tmp.path()/"missing.png"},0,2);
    rejected(std::vector<std::filesystem::path>{one,tmp.path()/"broken.png"},0,2);
    rejected(std::vector<std::filesystem::path>{one,one},0,2);
    rejected(std::vector<std::filesystem::path>{"relative.png"},0,2);
    rejected(std::vector<std::filesystem::path>{one},std::numeric_limits<double>::quiet_NaN(),2);
    rejected(std::vector<std::filesystem::path>{one},0,3);
    Artwork limited(tmp.path(),1);check(limited.create(4,4),"Cannot prepare a constrained history");
    const auto limited_before=limited.snapshot();const auto limited_selection=limited.selected();
    const auto limited_revision=limited.revision();
    check(!limited.import_image_sequence({one,two,ten},0,0,0) && limited.snapshot()==limited_before &&
          limited.selected()==limited_selection && limited.revision()==limited_revision,
          "A rejected history publication left a partial image sequence");
    return 0;
} catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); return 1; }

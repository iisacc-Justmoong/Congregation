#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent={5,1}; doc.timeline.frameCount=2;
    auto bitmap=makeRasterLayer(5,1,0);
    bitmap.pixels={0xff202020U,0x80606060U,0xffa0a0a0U,0xffe0e0e0U,0x00123456U};
    doc.assets.emplace_back(RasterAsset{"shared",std::move(bitmap)});
    doc.layers.emplace_back(StaticBitmapLayer{{"other","Other"},StaticSource{"shared"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint","Paint"},StaticSource{"shared"}});
    return doc;
}
const RasterLayer& pixels(const Document& doc,const char* id,FrameIndex frame) {
    const auto* layer=findLayer(doc,id);
    const auto* asset=layer ? resolveAssetAt(doc,*layer,frame) : nullptr;
    const auto* bitmap=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) throw std::runtime_error("Missing bitmap");
    return bitmap->pixels;
}
}

// The temporary workspace and all document data belong to the test caller.
// The operation must not touch the GUI or any system resource.
int main(int argc,char** argv) {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]);
        check(art.replace(fixture()) && art.select("paint") && art.save(argv[3]),"Cannot create an agent fixture");
        return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot decode the agent result");
        const auto& result=pixels(decoded.document,"paint",0).pixels;
        const auto mode=std::string_view(argv[3]);
        check(result[0]==0xff000000U && result[2]==0xffffffffU &&
              result[3]==(mode=="selected_area" ? 0xffe0e0e0U : 0xffffffffU),
              "The agent applied the wrong Equalize target");
        check(result[4]==0x00123456U && pixels(decoded.document,"paint",1).pixels==pixels(fixture(),"paint",0).pixels &&
              pixels(decoded.document,"other",0).pixels==pixels(fixture(),"other",0).pixels,
              "The agent changed hidden colors, another frame or a shared layer");
        return 0;
    }
    check(argc==2,"A test-resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(),"Cannot create an isolated test workspace");
    for (const auto target : {EqualizeTarget::selected_area,EqualizeTarget::entire_layer}) {
        Artwork art(temporary.path());
        check(art.replace(fixture()) && art.select("paint") &&
              art.apply_selection_mask(RasterMask{{5,1},{255,128,255,0,255}}),
              "Cannot prepare a partial selection");
        const auto before=art.snapshot();
        const auto selection=art.selection_mask_handle();
        check(art.equalize_image(target,0),"Selection-sampled equalization failed");
        const auto& output=pixels(art.document(),"paint",0).pixels;
        check(output[0]==0xff000000U && output[2]==0xffffffffU && output[4]==0x00123456U,
              "The chosen histogram, alpha, or hidden RGB is wrong");
        check(output[1]==(target==EqualizeTarget::selected_area ? 0x805a5a5aU : 0x80555555U),
              "Partial coverage must weight the sample and blend selected-only output");
        check(output[3]==(target==EqualizeTarget::selected_area ? 0xffe0e0e0U : 0xffffffffU),
              "The selected-only and entire-layer targets must differ outside the selection");
        check(art.selection_mask_handle()==selection &&
              pixels(art.document(),"paint",1).pixels==pixels(fixture(),"paint",0).pixels &&
              pixels(art.document(),"other",0).pixels==pixels(fixture(),"other",0).pixels,
              "Selection, other frames and shared assets must stay unchanged");
        const auto after=art.snapshot();
        check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
              "Equalize must publish one reversible history entry");
        const auto stable=art.snapshot();
        check(!art.equalize_image(target,2) && art.snapshot()==stable,
              "An invalid frame must not publish a partial edit");
    }
    Artwork full(temporary.path());
    check(full.replace(fixture()) && full.select("paint") &&
          full.equalize_image(EqualizeTarget::entire_layer,0),"Unselected Equalize failed");
    check(pixels(full.document(),"paint",0).pixels ==
          std::vector<std::uint32_t>{0xff000000U,0x80555555U,0xffaaaaaaU,0xffffffffU,0x00123456U},
          "Without a selection, the entire image must provide the sample");
    auto locked=fixture(); locked.relations.locks.setLayer("paint",LayerLock::Pixels);
    Artwork denied(temporary.path());
    check(denied.replace(std::move(locked)) && denied.select("paint"),"Cannot prepare a locked layer");
    const auto before=denied.snapshot();
    check(!denied.equalize_image(EqualizeTarget::entire_layer,0) && denied.snapshot()==before,
          "Equalize must respect pixel locks");
    Document wide; wide.extent={1028,1};
    auto raster=makeRasterLayer(1028,1,0xff202020U);
    for (std::size_t i=512;i<raster.pixels.size();++i) raster.pixels[i]=0xffa0a0a0U;
    wide.assets.emplace_back(RasterAsset{"wide",std::move(raster)});
    wide.layers.emplace_back(StaticBitmapLayer{{"wide","Wide"},StaticSource{"wide"}});
    Artwork tiled(temporary.path());
    check(tiled.replace(std::move(wide)) && tiled.equalize_image(EqualizeTarget::entire_layer,0),
          "A multi-tile Equalize failed");
    const auto& across=pixels(tiled.document(),"wide",0).pixels;
    check(across[0]==0xff000000U && across[511]==0xff000000U &&
          across[512]==0xffffffffU && across[1027]==0xffffffffU,
          "The global histogram must not restart at tile boundaries");
}

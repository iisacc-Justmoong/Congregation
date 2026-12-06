#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs=std::filesystem;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
std::string bytes(const std::vector<std::uint8_t>& value) {
    return {reinterpret_cast<const char*>(value.data()),value.size()};
}
}
int main(int argc,char** argv) try {
    check(argc==2,"test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(),"cannot create open-as resources");
    Artwork fixture(directory.path());
    check(fixture.create(8,6)&&fixture.add_layer("Source edit"),"cannot prepare source fixture");
    const auto native=directory.path()/"source.iisc";
    check(fixture.save(native),"cannot save native fixture");
    const auto disguised=directory.path()/"native.data";
    iiFileProvider::native::File::create(disguised,iiFileProvider::native::File::read(native));
    auto bitmap=makeRasterLayer(3,2,0xff4080c0U);
    iiSharedCanvas::BitmapExportOptions options; options.format="png";
    const auto encoded=iiSharedCanvas::encodeBitmap(bitmap,options);
    check(encoded.ok(),"cannot encode PNG fixture");
    const auto misleading=directory.path()/"image.jpg";
    iiFileProvider::native::File::create(misleading,bytes(encoded.bytes));
    const auto psd=iiSharedCanvas::encodePsd(fixture.document());
    check(psd.ok(),"cannot encode layered PSD fixture");
    const auto layered=directory.path()/"layered.data";
    iiFileProvider::native::File::create(layered,bytes(psd.bytes));

    Artwork document(directory.path());
    check(document.create(5,5)&&document.add_layer("Must survive"),"cannot prepare active document");
    const auto before=document.snapshot();
    check(!document.open_as(misleading,"jpeg") && document.snapshot()==before && document.can_undo(),
          "an incorrect requested decoder changed the active document");
    check(document.open_as(misleading,"png") && document.document().extent.width==3 &&
          document.document().extent.height==2 && document.source().empty(),
          "explicit PNG decoding used the misleading filename extension");
    const auto png=document.snapshot();
    check(!document.open_as(layered,"ora") && document.snapshot()==png,
          "a mismatched layered format replaced the current document");
    check(document.open_as(layered,"psd") && document.document().layers.size()>=2,
          "explicit PSD decoding did not preserve the layer structure");
    check(document.open_as(disguised,"iisc") && document.document().extent.width==8 &&
          document.document().extent.height==6 && document.document().layers.size()==fixture.document().layers.size() &&
          document.source().empty() && document.opened_source()==disguised,
          "a differently named native document lost its source or did not require Save As");
    const auto current=document.snapshot();
    check(!document.open_as(disguised,"unsupported") && document.snapshot()==current,
          "an unsupported decoder changed the active document");
    std::cout<<"OPEN_AS_INTEGRATION_OK\n"; return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }

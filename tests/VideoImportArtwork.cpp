#include <Canvas/Artwork.h>
#include <Document/VideoExtensions.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iiVisualCodec/VideoCodec.h>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace visual=ii::visual;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void movie(const std::filesystem::path& path) {
    std::array<std::uint8_t,16*8*4> red{},green{},blue{};
    for (std::size_t i=0;i<red.size();i+=4) { red[i]=green[i+1]=blue[i+2]=255;red[i+3]=green[i+3]=blue[i+3]=255; }
    const auto image=[](const auto& pixels) { return visual::image::ImageView{16,8,visual::image::PixelFormat::rgba8,0,pixels}; };
    const std::array frames{visual::video::FrameView{image(red),0,1},visual::video::FrameView{image(green),1,1},visual::video::FrameView{image(blue),2,1}};
    visual::video::EncodeOptions options;options.time_base={1,25}; const auto encoded=visual::video::encode(frames,options);
    if (!encoded) throw std::runtime_error(encoded.error().message);
    std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(encoded->data()),std::streamsize(encoded->size()));
    check(bool(out),"Cannot write isolated video fixture");
}
void inspect(const Document& document) {
    const auto* layer=std::get_if<VideoLayer>(&document.layers.back());
    const auto* asset=layer ? resolveAssetAt(document,document.layers.back(),2) : nullptr;
    const auto* video=asset ? std::get_if<VideoAsset>(asset) : nullptr;
    check(layer && layer->properties.frameRange==LayerFrameRange{2,4} && video && video->frames.size()==3,
          "Imported video frame range or content is wrong");
    check(video->frames[0].pixels[0]==0xffff0000U && video->frames[1].pixels[0]==0xff00ff00U &&
          video->frames[2].pixels[0]==0xff0000ffU, "Imported video pixels changed");
}
}
// The fixture is encoded and decoded in memory and stored in a caller-owned
// temporary directory. No application window, system dialog or device runs.
int main(int argc,char** argv) try {
    if (argc==5 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]);check(art.create(16,8) && art.timing(25,6) && art.save(argv[3]),"Cannot prepare document");
        movie(argv[4]);return 0;
    }
    if (argc==3 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot reopen imported video");inspect(decoded.document);return 0;
    }
    check(argc==2,"A test resource directory is required");
    check(video_import_supported(),"The enabled decoder backend was not reported");
    for (const auto ext:{".mp4",".M4V",".mov",".mkv",".webm",".avi"}) check(supported_video_extension(ext),"Supported video type missing");
    for (const auto ext:{"",".png",".mp4.exe",".pdf"}) check(!supported_video_extension(ext),"Non-video type was accepted");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]);check(tmp.isValid(),"Cannot create isolated resources");
    const auto input=tmp.path()/"영화.MKV";movie(input);
    Artwork art(tmp.path());check(art.create(16,8) && art.timing(25,6),"Cannot create document");
    const auto before=art.snapshot();const auto selected=art.selected();std::string warning;
    if (!art.import_video(input,0,0,2,&warning)) throw std::runtime_error("Video import failed: "+art.error());
    inspect(art.document());const auto after=art.snapshot();
    check(art.undo() && art.snapshot()==before && art.selected()==selected && art.redo() && art.snapshot()==after,
          "Video import is not one reversible edit");
    const auto output=tmp.path()/"result.iisc";check(art.save_copy(output,SaveCopyFormat::native),"Cannot save imported video");
    const auto bytes=iiFileProvider::native::File::read(output);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    check(decoded.ok(),"Cannot reopen imported video");inspect(decoded.document);
    check(art.undo() && art.can_redo(),"Cannot prepare failure history"); const auto revision=art.revision();
    check(!art.import_video(input,0,0,6) && art.snapshot()==before && art.revision()==revision && art.can_redo(),
          "Out-of-range frame changed the document");
    check(!art.import_video(tmp.path()/"not-a-video.png",0,0,2) && art.snapshot()==before && art.can_redo(),
          "A non-video path changed the document");
    check(!art.import_video(tmp.path()/"missing.mkv",0,0,2) && art.snapshot()==before && art.can_redo(),
          "A missing video changed the document");
    Artwork limited(tmp.path(),1);check(limited.create(16,8),"Cannot prepare a constrained history");
    const auto limited_before=limited.snapshot();const auto limited_selection=limited.selected();
    const auto limited_revision=limited.revision();
    check(!limited.import_video(input,0,0,0) && limited.snapshot()==limited_before &&
          limited.selected()==limited_selection && limited.revision()==limited_revision,
          "A rejected history publication left a partial video layer");
    return 0;
} catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); return 1; }

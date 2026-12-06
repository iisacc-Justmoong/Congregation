#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace fs=std::filesystem;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
std::span<const std::uint8_t> bytes(const std::string& value) {
    return {reinterpret_cast<const std::uint8_t*>(value.data()),value.size()};
}
}
int main(int argc,char** argv) try {
    check(argc==2,"test resources directory required");
    check(save_copy_format_for_path("copy.JPG")==SaveCopyFormat::jpeg &&
          save_copy_format_for_path("copy.TIF")==SaveCopyFormat::tiff &&
          save_copy_format_for_path("copy.iisc")==SaveCopyFormat::native &&
          !save_copy_format_for_path("copy.native") && !save_copy_format_for_path("copy.xyz"),
          "file selection did not resolve the supported formats and aliases");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);
    check(temp.isValid(),"cannot create format-copy resources");
    const auto dir=temp.path(),source=dir/"source.iisc";
    Artwork art(dir);
    check(art.create(8,6) && art.save(source) && art.add_layer() && art.set_pixel_aspect_ratio({2,1}),
          "cannot prepare document with unsaved state and non-square pixels");
    check(art.set_selection(SelectionGeometry::Rectangle,{1,1},{5,5}),"cannot prepare selection");
    const auto old_file=iiFileProvider::native::File::read(source), doc=art.snapshot();
    const auto revision=art.revision(); const auto selected=art.selected();
    const auto mask=art.selection_mask_handle();
    const auto undo=art.can_undo(), redo=art.can_redo();
    struct Entry {const char* extension;const char* decoder;SaveCopyFormat format;};
    constexpr std::array entries{
        Entry{"png","png",SaveCopyFormat::png},Entry{"jpg","jpeg",SaveCopyFormat::jpeg},
        Entry{"jpeg","jpeg",SaveCopyFormat::jpeg},Entry{"bmp","bmp",SaveCopyFormat::bmp},
        Entry{"tga","tga",SaveCopyFormat::tga},Entry{"webp","webp",SaveCopyFormat::webp},
        Entry{"tif","tiff",SaveCopyFormat::tiff},Entry{"tiff","tiff",SaveCopyFormat::tiff}};
    for (const auto& entry:entries) {
        const auto target=dir/(std::string("copy.")+entry.extension);
        iiFileProvider::native::File::write(target,"old result");
        if (!art.save_copy(target,entry.format)) throw std::runtime_error(std::string("cannot save ")+entry.extension+": "+art.error());
        const auto encoded=iiFileProvider::native::File::read(target);
        BitmapImportOptions options;options.format=entry.decoder;
        const auto decoded=decodeBitmap(bytes(encoded),options);
        check(decoded.ok() && decoded.asset.pixels.width==16 && decoded.asset.pixels.height==6,
              "copy did not produce a decodable display-aspect image");
        check(art.source()==source && art.snapshot()==doc && art.revision()==revision &&
              art.selected()==selected && art.selection_mask_handle()==mask &&
              art.can_undo()==undo && art.can_redo()==redo &&
              iiFileProvider::native::File::read(source)==old_file,
              "a bitmap copy changed source, selection or history");
    }
    const auto psd=dir/"copy.psd";
    std::vector<std::string> psd_warnings;
    if (!art.save_copy(psd,SaveCopyFormat::psd,&psd_warnings)) throw std::runtime_error("cannot save PSD: "+art.error());
    if (art.document().timeline.frameCount!=1 || !art.document().frames.empty())
        check(!psd_warnings.empty(),"PSD timeline projection warning was not returned");
    const auto encoded=iiFileProvider::native::File::read(psd);
    const auto layered=decodeLayeredDocument(bytes(encoded));
    if (!layered.ok()) std::cerr << "PSD decode error: " << layered.result.message << '\n';
    else if (layered.document.layers.empty()) std::cerr << "PSD decoded without layers\n";
    check(layered.ok() && !layered.document.layers.empty(),"PSD copy did not retain its layer projection");
    check(art.source()==source && art.snapshot()==doc && art.revision()==revision &&
          iiFileProvider::native::File::read(source)==old_file,"PSD copy changed the original document");
    const auto mismatch=dir/"mismatch.png";
    iiFileProvider::native::File::write(mismatch,"keep");
    std::vector<std::string> warnings{"unchanged"};
    check(!art.save_copy(mismatch,SaveCopyFormat::jpeg,&warnings) &&
          iiFileProvider::native::File::read(mismatch)=="keep" && warnings==std::vector<std::string>{"unchanged"},
          "format mismatch replaced the destination or warning output");
    check(!art.save_copy(dir/"unknown.bin",static_cast<SaveCopyFormat>(255)),"invalid format was accepted");
    check(!art.save_copy(dir/"legacy.png"),"legacy native-only API changed its contract");
    std::error_code error;
    const auto alias=dir/"source-alias.png";
    fs::create_hard_link(source,alias,error);
    if (!error) check(!art.save_copy(alias,SaveCopyFormat::png) &&
                      iiFileProvider::native::File::read(source)==old_file,
                      "bitmap copy accepted a hard link to the original");
    check(art.undo() && art.redo() && art.snapshot()==doc,"copy formats changed undo or redo");
    Document transparent;transparent.extent={2,2};
    transparent.assets.emplace_back(RasterAsset{"alpha",makeRasterLayer(2,2,0x80ff0000U)});
    transparent.layers.emplace_back(StaticBitmapLayer{{"alpha-layer","Alpha"},StaticSource{"alpha"}});
    Artwork alpha(dir);
    check(alpha.replace(std::move(transparent)) && alpha.save_copy(dir/"alpha.jpg",SaveCopyFormat::jpeg,&warnings) &&
          !warnings.empty(),"JPEG alpha flattening did not return an explicit warning");
    const auto alpha_bytes=iiFileProvider::native::File::read(dir/"alpha.jpg");
    const auto alpha_image=decodeBitmap(bytes(alpha_bytes));
    check(alpha_image.ok() && (alpha_image.asset.pixels.pixels.front() >> 24)==255,
          "JPEG copy did not composite transparency");
    std::cout<<"SAVE_COPY_FORMATS_INTEGRATION_OK\n";return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}

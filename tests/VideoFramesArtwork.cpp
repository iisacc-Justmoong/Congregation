#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
constexpr std::uint32_t red=0xffd02030U, green=0xff20d030U, blue=0xff2030d0U;
std::uint32_t pixel(const Document& document, const std::string& id, FrameIndex frame) {
    const auto* layer=findLayer(document,id); const auto* asset=layer ? resolveAssetAt(document,*layer,frame) : nullptr;
    const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    check(raster && !raster->pixels.pixels.empty(), "Video frame has no raster content"); return raster->pixels.pixels[0];
}
void contents(const Document& document, const std::string& id, FrameIndex start,
              std::initializer_list<std::uint32_t> expected) {
    for (auto value : expected) check(pixel(document,id,start++)==value, "Video frame order differs");
}
std::string fixture(Artwork& art, FrameIndex start=0) {
    check(art.create(4,4), "Cannot create canvas");
    if (start) { auto document=art.document(); document.timeline.frameCount=40; check(art.replace(std::move(document)), "Cannot extend fixture"); }
    check(art.add_blank_video_layer(start), "Cannot create blank video");
    FloodOptions direct; direct.current_layer=true; direct.target_current=true;
    for (const auto [offset,color] : std::array{std::pair{0U,red},std::pair{1U,green},std::pair{2U,blue}})
        if (!art.fill_at({1,1},color,start+offset,direct)) throw std::runtime_error("Cannot paint fixture: "+art.error());
    const auto id=art.selected(); contents(art.document(),id,start,{red,green,blue,0});
    return id;
}
}
// A private document and explicit resource directory isolate these tests from
// the user's documents, windows, devices and operating-system clipboard.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]); (void)fixture(art); check(art.save(argv[3]), "Cannot save fixture"); return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(), "Cannot decode result"); const auto id=layerProperties(decoded.document.layers.back()).id;
        const auto operation=std::string_view(argv[3]);
        if (operation=="insert") contents(decoded.document,id,0,{red,0,green,blue,0});
        else if (operation=="duplicate") contents(decoded.document,id,0,{red,green,green,blue,0});
        else if (operation=="delete") contents(decoded.document,id,0,{red,blue,0});
        else throw std::runtime_error("Unknown inspection");
        return 0;
    }
    check(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]); check(tmp.isValid(),"Cannot allocate resources");
    for (auto operation : {VideoFrameOperation::insert_blank,VideoFrameOperation::duplicate,VideoFrameOperation::remove}) {
        Artwork art(tmp.path()); const auto id=fixture(art); const auto before=art.snapshot();
        const auto original_length=art.document().timeline.frameCount;
        if (!art.edit_video_frame(operation,1)) throw std::runtime_error("Video frame edit failed: "+art.error());
        const auto& doc=art.document(); const auto* layer=findLayer(doc,id);
        check(layer && layerProperties(*layer).frameRange.has_value(), "Video range was lost");
        if (operation==VideoFrameOperation::insert_blank) contents(doc,id,0,{red,0,green,blue,0});
        else if (operation==VideoFrameOperation::duplicate) contents(doc,id,0,{red,green,green,blue,0});
        else contents(doc,id,0,{red,blue,0});
        check(doc.timeline.frameCount==(operation==VideoFrameOperation::remove ? original_length : original_length+1),
              "The document timeline changed incorrectly");
        check(layerProperties(*layer).frameRange->lastFrame==(operation==VideoFrameOperation::remove ? 118 : 120),
              "The layer exposure changed incorrectly");
        const auto after=art.snapshot();
        if (operation==VideoFrameOperation::duplicate) {
            FloodOptions direct; direct.current_layer=true; direct.target_current=true;
            check(art.fill_at({1,1},red,2,direct) && pixel(art.document(),id,1)==green && pixel(art.document(),id,2)==red,
                  "Duplicated frames did not detach on edit");
            check(art.undo() && art.snapshot()==after,"Undo did not restore the duplicate");
        }
        check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
              "Frame edit is not a reversible transaction");
        const auto path=tmp.path()/(std::to_string(static_cast<int>(operation))+".iisc");
        check(art.save_copy(path,SaveCopyFormat::native),"Cannot save video frame result");
        const auto bytes=iiFileProvider::native::File::read(path);
        const auto reopened=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(reopened.ok(),"Cannot reopen video frame result");
        if (operation==VideoFrameOperation::insert_blank) contents(reopened.document,id,0,{red,0,green,blue,0});
        else if (operation==VideoFrameOperation::duplicate) contents(reopened.document,id,0,{red,green,green,blue,0});
        else contents(reopened.document,id,0,{red,blue,0});
    }
    {
        Artwork art(tmp.path()); const auto id=fixture(art,23); const auto before=art.snapshot();
        check(art.edit_video_frame(VideoFrameOperation::insert_blank,23),"Cannot insert at a nonzero layer start");
        contents(art.document(),id,23,{0,red,green,blue,0});
        check(art.undo() && art.snapshot()==before,"Nonzero insertion did not undo");
        const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::remove,22) && art.snapshot()==before && art.revision()==revision && art.can_redo(),
              "Out-of-range edit changed the document or redo");
    }
    {
        Artwork art(tmp.path()); const auto id=fixture(art); auto doc=art.document();
        const auto* video=findLayer(doc,id); const auto* shared=resolveAssetAt(doc,*video,1);
        check(shared!=nullptr,"Missing shared fixture"); const auto shared_id=assetId(*shared);
        LayerProperties observer{"observer","Observer"}; observer.visible=false;
        doc.layers.emplace_back(StaticBitmapLayer{observer,StaticSource{shared_id}});
        check(art.replace(std::move(doc)) && art.select(id),"Cannot prepare shared asset fixture");
        check(art.edit_video_frame(VideoFrameOperation::remove,1) && findRasterAsset(art.document(),shared_id),
              "Deleting a frame destroyed a shared asset");
    }
    {
        Artwork art(tmp.path()); const auto id=fixture(art); auto doc=art.document();
        doc.relations.locks.setLayer(id,LayerLock::Structure);
        check(art.replace(std::move(doc)) && art.select(id),"Cannot prepare locked fixture");
        const auto before=art.snapshot();
        check(!art.edit_video_frame(VideoFrameOperation::insert_blank,1) && art.snapshot()==before,
              "A locked video frame changed");
    }
    return 0;
} catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); return 1; }

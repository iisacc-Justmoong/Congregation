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
constexpr std::uint32_t red=0xffd02030U, green=0xff20d030U, blue=0xff2030d0U;
void check(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }

// Own both sparse and finite frame content, plus a second layer that shares a
// source asset. The chosen negative tile verifies that no canvas flattening or
// origin normalization is needed for the frame-edit operation.
Document fixture(bool finite=false) {
    Document d; d.canvasMode=finite ? CanvasMode::Finite : CanvasMode::Infinite;
    d.infiniteCanvas.origin=finite ? CanvasOrigin{} : CanvasOrigin{-256,-256};
    d.extent=finite ? CanvasExtent{9000,9000} : CanvasExtent{512,512};d.timeline={{24,1},6};
    const int tile=finite ? 0 : -1;
    d.assets.emplace_back(ChunkedRasterAsset{"red",{{tile,tile,makeRasterLayer(256,256,red)}}});
    d.assets.emplace_back(RasterAsset{"green",makeRasterLayer(256,256,green)});
    d.assets.emplace_back(ChunkedRasterAsset{"blue",{{tile,tile,makeRasterLayer(256,256,blue)}}});
    LayerProperties observer{"observer","Observer"}; observer.visible=false;
    d.layers.emplace_back(StaticBitmapLayer{observer,StaticSource{"red"}});
    LayerProperties video{"video","Sparse video"}; video.frameRange=LayerFrameRange{1,3};
    d.layers.emplace_back(DynamicBitmapLayer{video,KeyframedSource{{0,2,3}}});
    d.frames={{0,{{"video","red"}}},{2,{{"video","green"}}},{3,{{"video","blue"}}}};
    return d;
}

// Inspect only owned document values; this never opens a device or a window.
std::uint32_t pixel(const Document& document,FrameIndex frame) {
    const auto* layer=findLayer(document,"video");
    const auto* asset=layer ? resolveAssetAt(document,*layer,frame) : nullptr;
    if (const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr)
        return raster->pixels.pixels[128*256+128];
    if (const auto* chunks=asset ? std::get_if<ChunkedRasterAsset>(asset) : nullptr) {
        const int tileIndex=document.canvasMode==CanvasMode::Finite ? 0 : -1;
        const auto* tile=findRasterChunk(*chunks,tileIndex,tileIndex);
        return tile ? tile->pixels.pixels[128*256+128] : 0;
    }
    throw std::runtime_error("A frame lost its bitmap asset");
}
void contents(const Document& document,std::initializer_list<std::uint32_t> values) {
    FrameIndex frame=1;
    for (auto value : values) check(pixel(document,frame++)==value,"Sparse frame order differs");
}
void inspect(const Document& document,std::string_view operation) {
    if (operation=="insert") contents(document,{0,red,green,blue});
    else if (operation=="duplicate") contents(document,{red,red,green,blue});
    else if (operation=="delete") contents(document,{green,blue});
    else throw std::runtime_error("Unknown fixture operation");
    check(findChunkedRasterAsset(document,"red")!=nullptr,"A shared source asset was removed");
}
void prepare(Artwork& art,bool finite=false) {
    if (!art.replace(fixture(finite))) throw std::runtime_error("Cannot prepare sparse fixture: "+art.error());
    check(art.select("video"),"Cannot select the sparse layer");
}
}

// All files are private caller-owned test resources, and no app or GUI runs.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        // The app intentionally opens finite documents only; retain the
        // negative-coordinate internal fixture in the in-process tests below.
        Artwork art(argv[2]);prepare(art,true);check(art.save(argv[3]),"Cannot save sparse fixture");return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot decode sparse fixture result");inspect(decoded.document,argv[3]);return 0;
    }
    check(argc==2,"An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]);check(tmp.isValid(),"Cannot allocate test resources");
    for (auto [operation,name] : std::array{std::pair{VideoFrameOperation::insert_blank,"insert"},
                                           std::pair{VideoFrameOperation::duplicate,"duplicate"},
                                           std::pair{VideoFrameOperation::remove,"delete"}}) {
        Artwork art(tmp.path());prepare(art);const auto before=art.snapshot();
        if (!art.edit_video_frame(operation,1)) throw std::runtime_error("Sparse edit failed: "+art.error());
        inspect(art.document(),name);const auto after=art.snapshot();
        check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
              "Sparse frame edit is not one reversible transaction");
        const auto path=tmp.path()/(std::string(name)+".iisc");
        check(art.save_copy(path,SaveCopyFormat::native),"Cannot save sparse frame result");
        const auto bytes=iiFileProvider::native::File::read(path);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot reopen sparse frame result");inspect(decoded.document,name);
        if (operation==VideoFrameOperation::duplicate) {
            BitmapBrush brush;brush.size=8;brush.argb=0xff000000U;brush.pressureToOpacityEnabled=false;
            StrokePoint point;point.position={-128,-128};point.time=1;
            if (!art.begin_input(point,brush,2) || !art.end_input(point))
                throw std::runtime_error("Cannot paint a duplicate: "+art.error());
            check(pixel(art.document(),1)==red && pixel(art.document(),2)!=red,
                  "Painting the duplicate changed the original sparse frame");
        }
    }
    {
        Artwork art(tmp.path());prepare(art,true);
        check(art.edit_video_frame(VideoFrameOperation::insert_blank,1),"Cannot edit a large finite sparse layer");
        inspect(art.document(),"insert");
    }
    {
        auto locked=fixture();locked.relations.locks.setLayer("video",LayerLock::Structure);
        Artwork art(tmp.path());check(art.replace(std::move(locked)) && art.select("video"),"Cannot prepare locked fixture");
        const auto before=art.snapshot();const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::insert_blank,1) && art.snapshot()==before && art.revision()==revision,
              "A locked sparse edit changed document state");
    }
    {
        Artwork art(tmp.path(),1);prepare(art);const auto before=art.snapshot();const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::insert_blank,1) && art.snapshot()==before && art.revision()==revision,
              "A history-budget failure changed the sparse document");
    }
    std::puts("VIDEO_CHUNK_FRAMES_ARTWORK_GREEN");return 0;
} catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what());return 1; }

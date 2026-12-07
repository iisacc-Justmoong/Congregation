#include <Application/VideoFrameMenuState.h>
#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <array>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// The document owns the video. Its hidden observer keeps a second reference
// to the very same source so edits cannot replace or modify original pixels.
Document fixture() {
    Document d; d.extent={1,1}; d.timeline={{48,1},8}; d.formatVersion.minor=30;
    d.assets.emplace_back(RasterAsset{"background",makeRasterLayer(1,1,0xff000000U)});
    d.assets.emplace_back(VideoAsset{"source",{24,1},{makeRasterLayer(1,1,0xffff0000U),
        makeRasterLayer(1,1,0xff00ff00U),makeRasterLayer(1,1,0xff0000ffU)}});
    d.layers.emplace_back(StaticBitmapLayer{{"background","Background"},StaticSource{"background"}});
    VideoLayer observer{{"observer","Observer"},StaticSource{"source"}};
    observer.properties.visible=false; d.layers.emplace_back(observer);
    VideoLayer video{{"video","Video"},StaticSource{"source"}};
    video.properties.frameRange=LayerFrameRange{2,7}; d.layers.emplace_back(video);
    return d;
}
void check(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Sample in document time rather than inspecting the representation of a
// particular planner; null denotes a transparent video frame.
void inspect(const Document& d,std::string_view operation) {
    const auto* layer=findVideoLayer(d,"video");
    check(layer!=nullptr,"Source video changed layer kind");
    std::vector<std::optional<FrameIndex>> expected;
    if (operation=="insert") expected={0,std::nullopt,0,1,1,2,2};
    else if (operation=="duplicate") expected={0,0,0,1,1,2,2};
    else if (operation=="delete") expected={0,1,1,2,2};
    else throw std::runtime_error("Unknown source video operation");
    check(layer->properties.frameRange==LayerFrameRange{2,FrameIndex(1+expected.size())},
          "Source video exposure changed incorrectly");
    for (std::size_t i=0;i<expected.size();++i)
        check(videoFrameIndexAt(d,*layer,FrameIndex(i+2))==expected[i],"Source video frame order differs");
    check(d.timeline.frameCount==(operation=="delete" ? 8U : 9U),"Shared timeline length differs");
    const auto* asset=findVideoAsset(d,"source");
    check(asset && asset->frames.size()==3 && asset->frames[1].pixels[0]==0xff00ff00U,
          "The owned video source was changed");
    const auto* observer=findVideoLayer(d,"observer");
    check(observer && std::get<StaticSource>(observer->source).assetId=="source",
          "A shared observer lost its video source");
}
void prepare(Artwork& art) {
    if (!art.replace(fixture())) throw std::runtime_error("Cannot prepare source fixture: "+art.error());
    check(art.select("video"),"Cannot select source video");
}
}

// All paths are caller-owned temporary resources. This test runs no app,
// native window, system clipboard, printer or external service.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]); prepare(art); check(art.save(argv[3]),"Cannot save source fixture"); return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot decode source video result"); inspect(decoded.document,argv[3]); return 0;
    }
    const bool edit_only=argc==3 && std::string_view(argv[1])=="--only-edit";
    check(argc==2 || edit_only,"An isolated resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[edit_only ? 2 : 1]);
    check(tmp.isValid(),"Cannot allocate test resources");
    for (auto [operation,name] : std::array{std::pair{VideoFrameOperation::insert_blank,"insert"},
                                           std::pair{VideoFrameOperation::duplicate,"duplicate"},
                                           std::pair{VideoFrameOperation::remove,"delete"}}) {
        Artwork art(tmp.path()); prepare(art); const auto before=art.snapshot();
        const std::array<std::string,1> selected{"video"};
        const auto menu=video_frame_menu_state(art.document(),selected,3,true,false,false);
        if (!edit_only) check(menu.edit && menu.remove,"A valid source video frame must enable its commands");
        if (!edit_only) {
            check(!video_frame_menu_state(art.document(),selected,3,false,false,false).edit &&
                  !video_frame_menu_state(art.document(),selected,3,true,true,false).edit &&
                  !video_frame_menu_state(art.document(),selected,3,true,false,true).edit,
                  "A busy, grouped, or mask-selected video must not enable frame edits");
        }
        if (!art.edit_video_frame(operation,3)) throw std::runtime_error("Source video edit failed: "+art.error());
        inspect(art.document(),name);
        if (operation==VideoFrameOperation::insert_blank) {
            const auto blank=video_frame_menu_state(art.document(),selected,3,true,false,false);
            if (!edit_only) check(blank.edit && blank.remove,"An inserted transparent frame must remain editable");
            check(renderFrame(art.document(),3).pixels.pixels[0]==0xff000000U,
                  "An inserted transparent frame hid the background");
        }
        const auto after=art.snapshot();
        check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
              "Source video editing is not a reversible transaction");
        const auto path=tmp.path()/(std::string(name)+".iisc");
        check(art.save_copy(path,SaveCopyFormat::native),"Cannot save source video result");
        const auto bytes=iiFileProvider::native::File::read(path);
        const auto reopened=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(reopened.ok(),"Cannot reopen source video result"); inspect(reopened.document,name);
    }
    {
        Artwork art(tmp.path()); prepare(art); const auto before=art.snapshot(); const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::insert_blank,1) && art.snapshot()==before && art.revision()==revision,
              "An out-of-range source video edit changed the document");
    }
    {
        Artwork art(tmp.path()); prepare(art);
        check(art.edit_video_frame(VideoFrameOperation::insert_blank,3),"Cannot insert a source-video blank");
        const auto first=art.snapshot();
        check(art.edit_video_frame(VideoFrameOperation::duplicate,3),"Cannot duplicate a transparent source-video frame");
        const auto* video=findVideoLayer(art.document(),"video");
        check(video && !videoFrameIndexAt(art.document(),*video,3) && !videoFrameIndexAt(art.document(),*video,4) &&
              videoFrameIndexAt(art.document(),*video,5)==0,"A repeated edit lost transparent or later source frames");
        check(art.undo() && art.snapshot()==first,"Undo did not restore the first frame edit");
    }
    {
        auto single=fixture(); findVideoLayer(single,"video")->properties.frameRange=LayerFrameRange{3,3};
        Artwork art(tmp.path()); check(art.replace(std::move(single)) && art.select("video"),"Cannot prepare one frame");
        const std::array<std::string,1> selected{"video"};
        const auto menu=video_frame_menu_state(art.document(),selected,3,true,false,false);
        if (!edit_only) check(menu.edit && !menu.remove,"A single source frame must not permit deletion");
        const auto before=art.snapshot();
        check(!art.edit_video_frame(VideoFrameOperation::remove,3) && art.snapshot()==before,
              "Deleting the last frame changed the document");
    }
    {
        auto locked=fixture(); locked.relations.locks.setLayer("video",LayerLock::Pixels);
        Artwork art(tmp.path()); check(art.replace(std::move(locked)) && art.select("video"),"Cannot prepare locked fixture");
        const auto before=art.snapshot(); const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::duplicate,3) && art.snapshot()==before && art.revision()==revision,
              "A locked source video edit changed the document");
    }
    {
        Artwork art(tmp.path(),1); prepare(art); const auto before=art.snapshot(); const auto revision=art.revision();
        check(!art.edit_video_frame(VideoFrameOperation::insert_blank,3) && art.snapshot()==before && art.revision()==revision,
              "A rejected history budget changed the source video");
    }
    std::puts("ORIGINAL_VIDEO_FRAMES_ARTWORK_GREEN"); return 0;
} catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); return 1; }

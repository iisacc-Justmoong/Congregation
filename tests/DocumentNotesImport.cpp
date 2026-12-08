#include <Application/AppMenu.h>
#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/NoteImport.h>
#include <iiFileProvider>
#if CONGREGATION_NOTE_VIEW_TEST
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>
#endif
#include <iiSharedCanvas>

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
using congregation::ui::Action;
namespace {
void require(bool value,const char *message) {if (!value) throw std::runtime_error(message);}
#if CONGREGATION_NOTE_VIEW_TEST
template<class T> T take(ii::core::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}
#endif
Document fixture() {
    Document document;document.extent={100,80};document.timeline.frameCount=1;
    document.pixelsPerInch=72.;
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(100,80,0xff112233U)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"pixels"}});
    return document;
}
ii::gui::AppMenuItem *find(std::span<ii::gui::AppMenuItem> items,std::string_view id) {
    for (auto &item:items) {
        if (item.id==id) return &item;
        if (auto *found=find(item.children,id)) return found;
    }
    return nullptr;
}
void menus() {
    for (auto host:std::array{ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                              ii::gui::HostBackend::wayland,ii::gui::HostBackend::x11}) {
        std::vector<Action> received;
        auto menu=application_menu([&](Action action) {received.push_back(action);},host);
        auto *import=find(menu,"import-notes"),*show=find(menu,"view-show-notes");
        require(import && !import->enabled && import->triggered && show && show->enabled && show->checked,
                "Document note commands are missing from a desktop menu");
        require(set_menu_command_state(menu,"import-notes","Notes…",true),"Cannot enable import");
        import->triggered();show->triggered();
        require(received==std::vector<Action>{Action::import_document_notes,Action::toggle_document_notes},
                "Document note menu callbacks reached the wrong owner");
        require(set_menu_checked(menu,"view-show-notes",false) && !show->checked,
                "Document note visibility is not reflected by the menu");
    }
}
void placement() {
    using namespace ii::document::pdf;
    TextNotes source{false,{{{0,0,100,80},0,1}},{{0,{10,20,30,40},"Review","Author",std::nullopt}}};
    auto canvas=note_import_canvas(fixture());canvas.pixels_per_inch=144.;
    auto result=plan_imported_document_notes(source,canvas,10);
    require(result && result->size()==1 && (*result)[0].x==20 && (*result)[0].y==80,
            "PDF coordinates did not preserve the physical position");
    source.pages[0].clockwiseRotation=90;
    result=plan_imported_document_notes(source,canvas,10);
    require(result && (*result)[0].x==40 && (*result)[0].y==20,"PDF rotation was not applied");
    source.pages[0].clockwiseRotation=0;canvas.pixels_per_inch.reset();
    result=plan_imported_document_notes(source,canvas,10);
    require(result && (*result)[0].x==10 && (*result)[0].y==40,"PDF page scale could not be inferred");
    source.isFdf=true;source.pages.clear();
    require(!plan_imported_document_notes(source,canvas,10),"FDF placement guessed a missing resolution");
    canvas.pixels_per_inch=72.;result=plan_imported_document_notes(source,canvas,10);
    require(result && (*result)[0].x==10 && (*result)[0].y==40,"FDF placement was incorrect");
    source.notes[0].pageIndex=1;
    require(!plan_imported_document_notes(source,canvas,10),"A different page was mixed into the canvas");
    source.notes[0].pageIndex=0;canvas.existing_notes=10;
    require(!plan_imported_document_notes(source,canvas,10),"Note count budget was ignored");
}
void artwork(const std::filesystem::path &root) {
    Artwork art(root);require(art.replace(fixture()),"Cannot create the note fixture");
    auto revision=art.revision(),generation=art.history_generation();
    std::vector<ImportedDocumentNote> notes{{"Review","Author",10,40,0xff336699U}};
    require(art.append_document_notes(notes,revision,generation,10) && art.document().notes.size()==1,
            "Cannot append document notes");
    require(!art.append_document_notes(notes,revision,generation,10) && art.document().notes.size()==1,
            "A stale import overwrote a document change");
    require(art.undo() && art.document().notes.empty() && art.redo() && art.document().notes.size()==1,
            "Import did not make one undoable edit");
    const auto output=root/"notes.iisc";require(art.save(output),"Cannot save imported notes");
    Artwork reopened(root);require(reopened.open(output) && reopened.document().notes==art.document().notes,
                                   "Imported notes did not survive reopening");
}
#if CONGREGATION_NOTE_VIEW_TEST
void view(const std::filesystem::path &root) {
    Artwork art(root);require(art.replace(fixture()),"Cannot create the note view fixture");
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) {task();});
    auto host=take(tree->content_host({},"notes-host",{160,160}));
    ii::gui::Widget surface;
    auto content=host.set_content([&](ii::gui::WidgetBuilder &builder) -> ii::core::Result<void> {
        auto item=builder.absolute_stack({},"notes-canvas",{160,160});
        if (!item) return std::unexpected(item.error());
        surface=*item;return {};
    });
    require(content.has_value(),"Cannot create the headless note surface");
    (void)take(tree->drawing_snapshot({160,160}));
    CanvasView canvas(art);canvas.rulers=false;canvas.attach(surface);
    art.document_prepared=[&](const auto &change,const auto &before,const auto &after) {
        canvas.prepare_change(change,before,after);
    };
    art.document_changed=[&](const auto &change) {canvas.refresh_change(change);};
    const auto markers=[&] {
        const auto frame=take(tree->drawing_snapshot({160,160}));std::size_t count=0;
        const auto inspect=[&](const auto &images) {
            for (const auto &item:images)
                if (item.image && item.image->width()==1 && item.image->height()==1 &&
                    std::ranges::equal(item.image->rgba(),std::array<std::uint8_t,4>{0x33,0x66,0x99,0xff})) ++count;
        };
        inspect(frame.images);for (const auto &overlay:frame.overlays) inspect(overlay.images);
        return count;
    };
    require(markers()==0,"A note marker appeared before import");
    require(art.append_document_notes({{"Review","Author",10,40,0xff336699U}},
            art.revision(),art.history_generation(),10) && markers()==1,
            "Import did not republish the note overlay");
    std::string status;canvas.status=[&](std::string message) {status=std::move(message);};
    const auto viewport=canvas.viewport();
    const double x=viewport.x+10*viewport.scale+2,y=viewport.y+40*viewport.scale+2;
    using K=ii::gui::WidgetInputKind;
    require(canvas.input({.kind=K::pointer_move,.x=x,.y=y}).has_value() && status=="Author: Review",
            "Hover did not expose the imported note text");
    canvas.document_notes_visible=false;canvas.render();
    require(markers()==0,"The Notes visibility setting left the marker visible");
    canvas.document_notes_visible=true;canvas.render();
    require(markers()==1 && art.undo() && markers()==0 && art.redo() && markers()==1,
            "Note visibility or undo/redo did not republish the overlay");
}
#endif
} // namespace
int main(int argc,char **argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(std::filesystem::path{argv[2]});
        require(art.replace(fixture()) && art.save(std::filesystem::path{argv[3]}),"Cannot save the fixture");
        return 0;
    }
    require(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary{std::filesystem::path{argv[1]}};
    require(temporary.isValid(),"Cannot allocate a note fixture");
    menus();placement();artwork(temporary.path());
#if CONGREGATION_NOTE_VIEW_TEST
    view(temporary.path());
#endif
    std::cout<<"DOCUMENT_NOTES_IMPORT_OK\n";return 0;
} catch (const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}

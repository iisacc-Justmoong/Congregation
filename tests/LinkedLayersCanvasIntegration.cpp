#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSharedCanvas>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class T> T take(ii::core::Result<T> value) {
    if (!value) throw std::runtime_error(value.error().message); return std::move(*value);
}
void good(ii::core::Result<void> value) { if (!value) throw std::runtime_error(value.error().message); }
}
int main(int argc,char** argv) try {
    check(argc==2,"an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);
    check(temp.isValid(),"cannot create linked canvas fixture");
    Document doc; doc.extent={16,8};
    doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xffffffffU)});
    for (const auto* id : {"a","b","c"})
        doc.layers.emplace_back(StaticBitmapLayer{{id,id},StaticSource{"pixels"}});
    layerProperties(doc.layers[1]).transform.translationX=4;
    layerProperties(doc.layers[2]).transform.translationX=10;
    Artwork art(temp.path());
    check(art.replace(std::move(doc)) && art.select_layers({"a","b"},"a") &&
          art.set_selected_layers_linked(true) && art.select("a"),"cannot link canvas fixture");
    const auto before=art.snapshot();
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"linked-host",{240,160})); ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder)->ii::core::Result<void>{
        auto item=builder.absolute_stack({},"linked-canvas",{240,160});
        if (!item) return std::unexpected(item.error()); surface=*item; return {};
    }));
    (void)take(tree->drawing_snapshot({240,160}));
    CanvasView canvas(art); canvas.rulers=false; canvas.attach(surface); canvas.tool="select";
    art.document_prepared=[&](const auto& change,const auto& old,const auto& next){canvas.prepare_change(change,old,next);};
    art.document_changed=[&](const auto& change){canvas.refresh_change(change);};
    const auto view=canvas.viewport();
    const auto x=[&](double value){return view.x+value*view.scale;};
    const auto y=[&](double value){return view.y+value*view.scale;};
    using K=ii::gui::WidgetInputKind;
    check(canvas.input({.kind=K::pointer_down,.x=x(1),.y=y(1),.buttons=1}).has_value(),"cannot begin linked drag");
    check(canvas.input({.kind=K::pointer_up,.x=x(3),.y=y(1)}).has_value(),"cannot finish linked drag");
    const auto position=[&](const char* id){return layerProperties(*findLayer(art.document(),id)).transform.translationX;};
    check(std::abs(position("a")-2)<1e-9 && std::abs(position("b")-6)<1e-9 && position("c")==10,
          "dragging a linked layer did not move its linked peer exactly once");
    check(art.undo() && art.snapshot()==before,"linked canvas drag was not one undoable edit");
    // Relationship-only group visibility edits change the composite without
    // editing a layer record. Cached tiles must be invalidated for local and
    // received edits, including their undo and redo paths.
    check(art.select_layers({"a","b"},"a") && art.group_selected_layers("visible-group","Visible group"),
          "cannot construct cached group fixture");
    canvas.render();
    const auto pixels = [&] {
        const auto frame = take(tree->drawing_snapshot({240,160}));
        std::vector<std::uint8_t> result;
        const auto collect = [&](const auto& images) {
            for (const auto& item : images) {
                if (!item.image || item.image->width() < 8 || item.image->height() < 8) continue;
                const auto rgba=item.image->rgba();
                result.insert(result.end(),rgba.begin(),rgba.end());
            }
        };
        collect(frame.images);
        for (const auto& overlay : frame.overlays) collect(overlay.images);
        return result;
    };
    const auto visible=pixels();check(!visible.empty(),"canvas did not present its cached raster");
    auto hidden=art.document();
    check(hidden.relations.groups.setVisible("visible-group",false),"cannot hide group fixture");
    const auto edit=encodeIiscEdit(art.document(),hidden);
    check(edit.ok() && art.receive_edit({reinterpret_cast<const char*>(edit.bytes.data()),edit.bytes.size()}),
          "cannot apply group visibility edit");
    const auto invisible=pixels();
    check(visible!=invisible,"group visibility edit left the cached canvas unchanged");
    check(art.undo() && pixels()==visible && art.redo() && pixels()==invisible,
          "group visibility undo and redo left stale canvas tiles");
    std::cout << "LINKED_LAYERS_CANVAS_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

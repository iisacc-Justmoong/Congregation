#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

using namespace iiSharedCanvas;
using namespace congregation::native;
namespace {
void check(bool value, const char *message) { if (!value) throw std::runtime_error(message); }
unsigned alpha(const Document &doc, int frame, int x, int y) {
    auto value = renderFrameRegion(doc, frame, {{x,y}, {1,1}}, {1,1});
    check(value.ok() && value.pixels.pixels.size() == 1, "render sample failed");
    return value.pixels.pixels[0] >> 24;
}
Document document(bool seeded) {
    Document d; d.extent={160,80}; d.timeline={{24,1},10};
    d.artboards.push_back({"board", "Board", {{40,0}, {100,80}}, 0, true});
    d.assets.emplace_back(RasterAsset{"other-asset",makeRasterLayer(100,80,0)});
    auto pixels = makeRasterLayer(100,80,0);
    if (seeded) pixels.pixels[40*100+10]=0xffff0000U;
    d.assets.emplace_back(RasterAsset{"paint",std::move(pixels)});
    d.layers.emplace_back(StaticBitmapLayer{{"other","Other"},StaticSource{"other-asset"}});
    StaticBitmapLayer layer{{"layer","Paint"},StaticSource{"paint"}};
    layer.properties.artboardId="board";
    layer.properties.transform.translationX=3;
    layer.properties.motion={{0,MotionValue{.position={0,0}}},{4,MotionValue{.position={20,0}}}};
    d.layers.emplace_back(layer);
    return d;
}
void send(CanvasView &view, ii::gui::WidgetInputKind kind, double x, double y) {
    ii::gui::WidgetInput event; event.kind=kind; event.x=x; event.y=y; event.buttons=1;
    auto result=view.input(event);
    check(result.has_value(), "view input returned an error");
}
}
int main(int argc,char **argv) {
    try {
        check(argc==2,"expected test mode");
        const std::string_view mode(argv[1]);
        const std::filesystem::path parent = std::filesystem::temp_directory_path();
        std::filesystem::create_directories(parent);
        iiFileProvider::native::TemporaryDirectory temp(parent);
        check(temp.isValid(),"temporary directory failed");
        Artwork art(temp.path());
        check(art.replace(document(mode=="eyedropper" || mode=="selection" || mode=="fill" || mode=="wand")),"document creation failed");
        CanvasView view(art); view.brush_size=8; view.color=0xffff0000U; view.set_frame(4);
        using K=ii::gui::WidgetInputKind;
        if (mode=="absolute-zoom") {
            view.resize({0,0,800,600});
            view.zoom(1.5);
            auto before=view.viewport();
            const double centerX=(before.width/2-before.x)/before.scale;
            const double centerY=(before.height/2-before.y)/before.scale;
            view.set_zoom(1.0);
            auto one=view.viewport();
            check(one.scale==1.0 && std::abs((one.width/2-one.x)/one.scale-centerX)<1e-9 &&
                  std::abs((one.height/2-one.y)/one.scale-centerY)<1e-9,"100 percent changed the viewport center");
            view.set_zoom(2.0);
            auto two=view.viewport();
            check(two.scale==2.0 && std::abs((two.width/2-two.x)/two.scale-centerX)<1e-9 &&
                  std::abs((two.height/2-two.y)/two.scale-centerY)<1e-9,"200 percent changed the viewport center");
            view.set_zoom(0);
            view.set_zoom(std::numeric_limits<double>::quiet_NaN());
            check(view.viewport().scale==2.0,"invalid absolute zoom changed the viewport");
        } else if (mode=="ruler") {
            check(art.select("other"), "cannot select world layer");
            check(art.active_canvas_region() == CanvasRegion{{0,0},{160,80}}, "world layer ruler has wrong canvas");
            check(art.select("layer"), "cannot select artboard layer");
            check(art.active_canvas_region() == CanvasRegion{{40,0},{100,80}}, "ruler did not switch to active artboard");
        } else if (mode=="paint") {
            send(view,K::pointer_down,73,40); send(view,K::pointer_up,73,40);
            const auto intended=alpha(art.document(),4,73,40), displaced=alpha(art.document(),4,93,40);
            std::cout << "view_intended_alpha=" << intended << " displaced_alpha=" << displaced << '\n';
            check(intended>0 && displaced==0,"view did not pass the displayed frame to painting");
        } else if (mode=="eyedropper") {
            check(alpha(art.document(),4,73,40)>0 && alpha(art.document(),0,73,40)==0,"eyedropper control");
            std::uint32_t picked=0;
            int samples=0;
            view.color_picked=[&](std::uint32_t color){picked=color; ++samples;};
            // A temporary sampler owns the entire left-button gesture and
            // reads the visible frame without starting or committing paint.
            const auto revision=art.revision();
            view.color=0xff0000ffU;
            auto sample=view.input({.kind=K::pointer_down,.x=73,.y=40,.alt=true,.buttons=1});
            check(sample && *sample && picked==0xffff0000U && view.color==picked &&
                  view.tool=="brush" && !art.stroke_active(),
                  "Option-click did not sample the visible frame as the active brush");
            send(view,K::pointer_move,88,40);
            send(view,K::pointer_up,88,40);
            check(samples==1 && art.revision()==revision && !art.stroke_active() && !view.interaction_active(),
                  "Temporary eyedropper repeated the sample, painted, or retained capture");
            picked=0;
            view.tool="eyedropper"; send(view,K::pointer_down,73,40);
            std::cout << "picked=" << picked << '\n';
            check(picked==0xffff0000U,"eyedropper did not sample the displayed frame");
        } else if (mode=="selection") {
            check(art.select("other"),"cannot select control layer");
            view.tool="select"; send(view,K::pointer_down,73,40);
            std::cout << "selected=" << art.selected() << '\n';
            check(art.selected()=="layer","hit test did not use the displayed frame");
        } else if (mode=="fill") {
            check(alpha(art.document(),4,73,40)>0 && alpha(art.document(),0,73,40)==0,"fill frame control");
            view.tool="fill"; view.color=0xff00ff00U; send(view,K::pointer_down,73,40);
            auto painted=renderFrameRegion(art.document(),4,{{73,40},{1,1}},{1,1});
            auto distant=renderFrameRegion(art.document(),4,{{5,5},{1,1}},{1,1});
            check(painted.ok() && painted.pixels.pixels[0]==0xff00ff00U,"fill did not color the displayed frame target");
            check(distant.ok() && (distant.pixels.pixels[0]>>24)==0,"fill sampled an unrelated frame region");
        } else if (mode=="wand") {
            check(alpha(art.document(),4,73,40)>0 && alpha(art.document(),0,73,40)==0,"wand frame control");
            const auto revision=art.revision();
            view.tool="magic-wand";view.selection_antialias=false;send(view,K::pointer_down,73,40);
            check(art.selection_mask() && art.selection_mask()->alpha[40*160+73]==255 &&
                  art.selection_mask()->alpha[5*160+5]==0,"binary wand did not sample the displayed frame");
            check(art.revision()==revision && art.undo() && !art.selection_mask(),"binary wand selection altered document or failed undo");
            view.selection_antialias=true;send(view,K::pointer_down,73,40);
            check(art.selection_mask() && art.selection_mask()->alpha[40*160+73]>0 &&
                  art.selection_mask()->alpha[5*160+5]==0,"antialiased wand did not sample the displayed frame");
            check(art.revision()==revision && art.undo() && !art.selection_mask(),"antialiased wand altered document or failed undo");
        } else if (mode=="cancel") {
            const auto revision=art.revision();
            send(view,K::pointer_down,73,40);
            check(art.stroke_active(),"stroke did not start");
            view.set_frame(0);
            check(!art.stroke_active() && art.revision()==revision,"frame change did not cancel the active stroke");
            send(view,K::pointer_up,73,40);
            check(art.revision()==revision,"release committed a cancelled stroke");
        } else throw std::runtime_error("unknown test mode");
    } catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}

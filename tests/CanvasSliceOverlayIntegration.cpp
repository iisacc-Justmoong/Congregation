#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class T> T take(ii::core::Result<T> value) {
    if (!value) {
        if (value.error().cause) std::rethrow_exception(value.error().cause);
        throw std::runtime_error(value.error().message);
    }
    return std::move(*value);
}
void good(ii::core::Result<void> value) {
    if (!value) {
        if (value.error().cause) std::rethrow_exception(value.error().cause);
        throw std::runtime_error(value.error().message);
    }
}
Document fixture() {
    Document document; document.extent={32,32};
    document.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(4,4,0xff112233)});
    LayerProperties layer{"a","A"}; layer.transform.translationX=4; layer.transform.translationY=5;
    document.layers.emplace_back(StaticBitmapLayer{std::move(layer),StaticSource{"pixels"}});
    document.relations.slices={{"slice-a","a"}};
    return document;
}
template<class Frame> auto panels(const Frame& frame) {
    std::vector<std::tuple<float,float,float,float>> result;
    const auto add=[&](const auto& list) {
        for (const auto& item:list)
            result.emplace_back(item.bounds.x,item.bounds.y,item.bounds.width,item.bounds.height);
    };
    add(frame.panels); for (const auto& layer:frame.overlays) add(layer.panels);
    std::sort(result.begin(),result.end()); return result;
}
}

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    require(directory.isValid(),"cannot create isolated overlay resources");
    Artwork artwork(directory.path());
    require(artwork.replace(fixture()) && artwork.select_layers({"a"},"a"),"cannot create the slice fixture");
    const auto before=artwork.snapshot(); const auto revision=artwork.revision();
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"slice-canvas-host",{160,160}));
    ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder)->ii::core::Result<void>{
        auto root=builder.absolute_stack({},"slice-canvas",{160,160});
        if (!root) return std::unexpected(root.error()); surface=*root; return {};
    }));
    (void)take(tree->drawing_snapshot({160,160}));
    CanvasView canvas(artwork); canvas.rulers=false; canvas.grid=false; canvas.selection_edges=false;
    canvas.slices=false; canvas.attach(surface); canvas.render();
    const auto hidden=panels(take(tree->drawing_snapshot({160,160})));
    canvas.slices=true; canvas.render();
    const auto shown=panels(take(tree->drawing_snapshot({160,160})));
    require(shown.size()>hidden.size(),"showing slices did not paint explicit and automatic edges");
    canvas.extras=false; canvas.render();
    require(panels(take(tree->drawing_snapshot({160,160})))==hidden && canvas.slices,
            "Extras did not hide slices while preserving their own setting");
    canvas.extras=true; canvas.render();
    require(panels(take(tree->drawing_snapshot({160,160})))==shown &&
            artwork.snapshot()==before && artwork.revision()==revision,
            "restoring slice visibility edited the document or lost its layout");
    require(artwork.translate_selected_layers(3,2),"cannot move the source layer");
    canvas.render(); const auto moved=panels(take(tree->drawing_snapshot({160,160})));
    require(moved!=shown,"the cached overlay did not follow a source-layer edit");
    require(artwork.undo(),"cannot undo the source-layer edit");
    canvas.render();
    require(panels(take(tree->drawing_snapshot({160,160})))==shown,
            "undo did not restore the derived slice overlay");
    require(canvas.set_view_flipped(true),"cannot reflect the slice view");
    canvas.render(); const auto flipped=panels(take(tree->drawing_snapshot({160,160})));
    require(flipped.size()==shown.size() && flipped!=shown && artwork.snapshot()==before,
            "view reflection did not preserve and mirror the slice overlay");
    std::cout<<"CANVAS_SLICE_OVERLAY_OK\n"; return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }

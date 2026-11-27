#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;

namespace {
// Keep failure messages focused on the observable canvas behavior.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Deliver pointer input through the same canvas route as a native widget.
void send(CanvasView& view, ii::gui::WidgetInputKind kind, double x, double y) {
    ii::gui::WidgetInput event;
    event.kind = kind; event.x = x; event.y = y;
    event.buttons = kind == ii::gui::WidgetInputKind::pointer_up ? 0 : 1;
    require(view.input(event).has_value(), "canvas rejected mask input");
}

// Resolve the selected layer's raster mask without exposing its mutable pixels.
const RasterLayer& pixels(const Artwork& art) {
    const auto* item = iiSharedCanvas::findLayer(art.document(), art.selected());
    require(item && iiSharedCanvas::layerProperties(*item).appearance.rasterMask, "mask missing");
    const auto& mask = *iiSharedCanvas::layerProperties(*item).appearance.rasterMask;
    const auto* asset = iiSharedCanvas::findRasterAsset(art.document(), mask.assetId);
    require(asset != nullptr, "mask asset missing");
    return asset->pixels;
}
}

int main(int argc, char** argv) try {
    require(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(), "cannot create isolated test resources");
    Artwork artwork(directory.path());
    require(artwork.create(32, 32) && artwork.create_layer_mask(), "cannot create masked canvas");
    const auto content = iiSharedCanvas::findRasterAsset(artwork.document(), "paint")->pixels.pixels;
    CanvasView view(artwork);
    view.tool = "brush"; view.color = 0xff000000U; view.brush_size = 6; view.opacity = 1;
    using K = ii::gui::WidgetInputKind;
    send(view, K::pointer_down, 6, 8); send(view, K::pointer_move, 8, 8); send(view, K::pointer_up, 10, 8);
    require((pixels(artwork).pixels[8 * 32 + 8] & 255U) < 100, "canvas brush did not paint the active mask");
    require(iiSharedCanvas::findRasterAsset(artwork.document(), "paint")->pixels.pixels == content,
            "canvas mask brush modified layer pixels");
    const auto before = artwork.snapshot();
    std::string status;
    view.status = [&](std::string message) { status = std::move(message); };
    view.tool = "fill";
    send(view, K::pointer_down, 8, 8); send(view, K::pointer_up, 8, 8);
    require(artwork.snapshot() == before && status.find("brush or eraser") != std::string::npos,
            "unsupported mask tool edited the document or omitted its explanation");
    view.tool = "eraser";
    send(view, K::pointer_down, 6, 8); send(view, K::pointer_up, 10, 8);
    require((pixels(artwork).pixels[8 * 32 + 8] & 255U) > 150, "canvas eraser did not restore mask coverage");
    require(artwork.undo() && artwork.snapshot() == before, "canvas mask eraser did not undo");
    std::cout << "mask canvas passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

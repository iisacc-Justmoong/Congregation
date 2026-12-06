#include <Canvas/Artwork.h>
#include <Canvas/SelectionColorExpansion.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include <variant>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
Document fixture() {
    Document document;
    document.extent = {7, 1};
    auto pixels = makeRasterLayer(7, 1, 0);
    pixels.pixels = {0xff112233,0xff112233,0xff998877,0xff112233,0xff998877,0xff44bb55,0xff44bb55};
    document.assets.emplace_back(RasterAsset{"colors", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"color-layer", "Colors"}, StaticSource{"colors"}});
    return document;
}
// Product orchestration owns the handles through planning and publication.
bool expand(Artwork& art, bool contiguous, bool current_layer=true, FrameIndex frame=0, double tolerance=0) {
    auto dense = art.selection_mask_handle();
    auto tiled = art.tiled_selection_handle();
    auto result = expand_selection_colors({art.document(), art.selected(), frame, dense.get(), tiled.get(),
                                            tolerance, current_layer, false, contiguous});
    if (!result) return false;
    return std::visit([&](auto&& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, RasterMask>) return art.apply_selection_mask(std::move(value));
        else return art.apply_tiled_selection_mask(std::move(value));
    }, std::move(*result));
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    check(temporary.isValid(), "cannot create isolated selection resources");
    Artwork art(temporary.path());
    check(art.replace(fixture()) && art.apply_selection_mask({{7,1},{128,0,0,0,0,255,0}}),
          "cannot create selection color fixture");
    const auto snapshot=art.snapshot();
    const auto revision=art.revision();
    check(expand(art,true), "cannot grow the selection");
    check(art.selection_mask()->alpha==std::vector<std::uint8_t>({128,255,0,0,0,255,255}),
          "grow selected an unrelated or disconnected color");
    check(art.snapshot()==snapshot && art.revision()==revision && art.undo() &&
          art.selection_mask()->alpha==std::vector<std::uint8_t>({128,0,0,0,0,255,0}) &&
          art.redo() && art.selection_mask()->alpha==std::vector<std::uint8_t>({128,255,0,0,0,255,255}),
          "grow did not preserve document state or selection history");
    check(art.undo() && expand(art,false), "cannot select similar colors");
    check(art.selection_mask()->alpha==std::vector<std::uint8_t>({128,255,0,255,0,255,255}) &&
          art.snapshot()==snapshot && art.revision()==revision,
          "similar did not include disconnected matching colors");
    check(art.clear_selection(), "cannot clear selection");
    const auto before=art.snapshot(); const auto beforeRevision=art.revision();
    check(!expand(art,false) && !art.has_selection() && art.snapshot()==before && art.revision()==beforeRevision,
          "missing selection changed the document or selection");

    Document samples;
    samples.extent={3,1};
    auto background=makeRasterLayer(3,1,0);
    background.pixels={0xffff0000,0xff000000,0xff0000ff};
    samples.assets.emplace_back(RasterAsset{"backdrop",std::move(background)});
    samples.layers.emplace_back(StaticBitmapLayer{{"background-layer","Background"},StaticSource{"backdrop"}});
    auto foreground=makeRasterLayer(3,1,0);
    foreground.pixels={0x00ff0000,0xff00ff00,0x000000ff};
    samples.assets.emplace_back(RasterAsset{"foreground",std::move(foreground)});
    samples.layers.emplace_back(StaticBitmapLayer{{"foreground-layer","Foreground"},StaticSource{"foreground"}});
    Artwork sampled(temporary.path());
    check(sampled.replace(std::move(samples)) && sampled.apply_selection_mask({{3,1},{128,0,0}}),
          "cannot create the color sampling fixture");
    check(expand(sampled,false,true) && sampled.selection_mask()->alpha==std::vector<std::uint8_t>({128,0,255}),
          "current-layer sampling failed to match transparent pixels with different hidden RGB");
    check(sampled.undo() && expand(sampled,false,false) &&
          sampled.selection_mask()->alpha==std::vector<std::uint8_t>({128,0,0}),
          "composite sampling ignored the visible layers below the selected layer");

    auto timed=fixture(); timed.timeline.frameCount=2;
    layerProperties(*findLayer(timed,"color-layer")).frameRange=LayerFrameRange{1,1};
    Artwork animation(temporary.path());
    check(animation.replace(std::move(timed)) && animation.apply_selection_mask({{7,1},{128,0,0,0,0,255,0}}),
          "cannot create the frame-limited selection fixture");
    const auto frameBefore=animation.selection_mask_handle();
    check(!expand(animation,true,true,0) && animation.selection_mask_handle()==frameBefore &&
          expand(animation,true,true,1), "color expansion did not honor the current frame");

    const auto invalidBefore=animation.selection_mask_handle();
    check(!expand(animation,false,true,1,-0.01) && animation.selection_mask_handle()==invalidBefore,
          "invalid tolerance changed the selection");

    Document large;
    large.extent={9000,9000};
    large.assets.emplace_back(RasterAsset{"large-colors",makeRasterLayer(8,8,0)});
    large.layers.emplace_back(StaticBitmapLayer{{"large-layer","Large"},StaticSource{"large-colors"}});
    Artwork budget(temporary.path());
    check(budget.replace(std::move(large)) && budget.set_selection(SelectionGeometry::Rectangle,{0,0},{2,2}),
          "cannot create the large selection fixture");
    const auto original=budget.tiled_selection_handle();
    check(original && !expand(budget,true) && budget.tiled_selection_handle()==original,
          "over-budget expansion changed a sparse selection");
    std::cout << "SELECTION_COLOR_EXPANSION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

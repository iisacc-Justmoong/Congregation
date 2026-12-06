#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
RasterMask square(int x0, int y0, int x1, int y1) {
    RasterMask result{{7,7},std::vector<std::uint8_t>(49)};
    for (int y=y0;y<y1;++y) for(int x=x0;x<x1;++x) result.alpha[std::size_t(y)*7+x]=255;
    return result;
}
}
int main(int argc, char** argv) try {
    check(argc==2,"resources directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(),"cannot create selection fixture");
    Artwork art(directory.path());
    check(art.create(7,7) && !art.resize_selection(SelectionResize::Expand,1),"missing selection must fail");
    const auto original=square(2,2,5,5), grown=square(1,1,6,6);
    check(art.apply_selection_mask(original),"cannot create original selection");
    const auto doc=art.snapshot(); const auto revision=art.revision();
    check(art.resize_selection(SelectionResize::Expand,1) && art.selection_mask()->alpha==grown.alpha,
          "expand did not grow the selection by one pixel");
    check(art.snapshot()==doc && art.revision()==revision && art.undo() && art.selection_mask()->alpha==original.alpha,
          "expand changed the document or did not undo");
    check(!art.resize_selection(SelectionResize::Expand,0) &&
          !art.resize_selection(SelectionResize::Expand,101) &&
          !art.resize_selection(SelectionResize::Contract,std::numeric_limits<std::uint32_t>::max()) &&
          art.selection_mask()->alpha==original.alpha && art.can_redo(),
          "invalid radius changed selection or discarded redo");
    check(art.redo() && art.selection_mask()->alpha==grown.alpha &&
          art.resize_selection(SelectionResize::Contract,1) && art.selection_mask()->alpha==original.alpha,
          "contract or redo failed");
    check(art.undo() && art.selection_mask()->alpha==grown.alpha && art.redo() && art.selection_mask()->alpha==original.alpha,
          "contract was not a single exact history operation");

    check(art.apply_selection_mask(square(0,1,3,4)) && art.resize_selection(SelectionResize::Contract,1),
          "cannot contract an edge selection");
    check(art.selection_mask()->alpha==square(0,2,2,3).alpha,
          "contract incorrectly moved a boundary lying on the canvas edge");
    check(art.apply_selection_mask(square(0,0,7,7)),"cannot select the canvas");
    check(art.apply_selection_mask(original) && art.undo() && art.can_redo(),
          "cannot prepare the no-op redo fixture");
    check(art.resize_selection(SelectionResize::Contract,1) && art.selection_mask()->alpha==square(0,0,7,7).alpha &&
          art.can_redo() && art.redo() && art.selection_mask()->alpha==original.alpha,
          "a no-op contract moved the canvas boundary or discarded redo");
    check(art.apply_selection_mask(square(3,3,4,4)) && art.resize_selection(SelectionResize::Contract,1) &&
          !art.has_selection() && art.undo() && art.selection_mask()->alpha==square(3,3,4,4).alpha,
          "contracting away the last pixel did not clear and restore the selection");

    Artwork limited(directory.path(),1024);
    check(limited.create(7,7) && limited.apply_selection_mask(original),"cannot create limited-budget selection");
    const auto limited_selection=limited.selection_mask_handle();
    const auto limited_document=limited.snapshot();
    check(!limited.resize_selection(SelectionResize::Expand,30) &&
          limited.selection_mask_handle()==limited_selection && limited.snapshot()==limited_document,
          "work-budget failure changed the selection or document");

    Document large;large.extent={9000,9000};
    large.assets.emplace_back(RasterAsset{"tiny",makeRasterLayer(1,1,0xffffffffU)});
    large.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"tiny"}});
    Artwork tiled(directory.path());
    check(tiled.replace(std::move(large)) && tiled.set_selection(SelectionGeometry::Rectangle,{20,20},{24,24},
          MaskOperation::Replace,{.antialias=false,.feather=0}),"cannot create tiled selection");
    const auto before=tiled.tiled_selection_handle();
    check(before && tiled.resize_selection(SelectionResize::Expand,1),"cannot expand tiled selection");
    const auto after=tiled.tiled_selection_handle();
    check(after && after->coverage(19,21)==255 && after->coverage(18,21)==0,
          "expanded tiled selection has incorrect coverage");
    check(tiled.undo() && tiled.tiled_selection_handle()->equivalent(*before) &&
          tiled.redo() && tiled.tiled_selection_handle()->equivalent(*after),"tiled history is not exact");
    check(tiled.resize_selection(SelectionResize::Contract,1) &&
          tiled.tiled_selection_handle()->equivalent(*before),"tiled contract did not restore original coverage");
    std::cout << "SELECTION_RESIZE_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

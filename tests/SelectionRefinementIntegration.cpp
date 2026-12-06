#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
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
    for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) result.alpha[std::size_t(y)*7+x]=255;
    return result;
}
// A direct small reference checks the optimized SDK independently, including
// partial coverage and zero samples outside the document canvas.
RasterMask reference(const RasterMask& input, SelectionRefinement operation, unsigned amount) {
    RasterMask result{input.extent,std::vector<std::uint8_t>(input.alpha.size())};
    auto sample=[&](int x,int y) -> std::uint8_t {
        return x<0 || y<0 || x>=7 || y>=7 ? 0 : input.alpha[std::size_t(y)*7+x];
    };
    for (int y=0;y<7;++y) for (int x=0;x<7;++x) {
        if (operation==SelectionRefinement::Border) {
            int maximum=0,minimum=255;
            const int outer=int((amount+1)/2),inner=int(amount/2);
            for(int dy=-outer;dy<=outer;++dy) for(int dx=-outer;dx<=outer;++dx)
                maximum=std::max(maximum,int(sample(x+dx,y+dy)));
            for(int dy=-inner;dy<=inner;++dy) for(int dx=-inner;dx<=inner;++dx)
                minimum=std::min(minimum,int(sample(x+dx,y+dy)));
            result.alpha[std::size_t(y)*7+x]=std::uint8_t(maximum-minimum);
        } else {
            std::vector<std::uint8_t> values;
            const int radius=int(amount);
            for(int dy=-radius;dy<=radius;++dy) for(int dx=-radius;dx<=radius;++dx)
                values.push_back(sample(x+dx,y+dy));
            std::nth_element(values.begin(),values.begin()+values.size()/2,values.end());
            result.alpha[std::size_t(y)*7+x]=values[values.size()/2];
        }
    }
    return result;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"resources directory required");
    iiFileProvider::native::TemporaryDirectory dir(argv[1]);
    check(dir.isValid(),"cannot create selection fixture");
    Artwork art(dir.path());
    check(art.create(7,7) && !art.refine_selection(SelectionRefinement::Border,2),"missing selection must fail");
    auto input=square(2,2,5,5);
    check(art.apply_selection_mask(input),"cannot create selection");
    const auto document=art.snapshot(); const auto revision=art.revision();
    const auto expected=reference(input,SelectionRefinement::Border,2);
    check(art.refine_selection(SelectionRefinement::Border,2) && art.selection_mask()->alpha==expected.alpha,
          "border must include the inside and outside of the boundary");
    check(art.snapshot()==document && art.revision()==revision && art.undo() && art.selection_mask()->alpha==input.alpha,
          "border changed the document or failed to undo");
    check(!art.refine_selection(SelectionRefinement::Border,0) &&
          !art.refine_selection(SelectionRefinement::Border,201) &&
          !art.refine_selection(SelectionRefinement::Smooth,0) &&
          !art.refine_selection(SelectionRefinement::Smooth,101) &&
          !art.refine_selection(SelectionRefinement::Smooth,std::numeric_limits<std::uint32_t>::max()) &&
          art.selection_mask()->alpha==input.alpha && art.can_redo(),
          "invalid input changed selection or discarded redo");
    check(art.redo() && art.selection_mask()->alpha==expected.alpha && art.undo(),"border redo is not exact");

    RasterMask soft{{7,7},std::vector<std::uint8_t>(49)};
    for (int y=0;y<7;++y) for (int x=0;x<7;++x)
        soft.alpha[std::size_t(y)*7+x]=std::uint8_t((x*31+y*19)%256);
    for (auto operation : {SelectionRefinement::Border,SelectionRefinement::Smooth}) {
        for (unsigned amount : {1U,2U,3U}) {
            check(art.apply_selection_mask(soft),"cannot create partial-coverage selection");
            const auto before=art.snapshot(); const auto want=reference(soft,operation,amount);
            check(art.refine_selection(operation,amount) && art.selection_mask() && art.selection_mask()->alpha==want.alpha,
                  "refinement differs from independent coverage reference");
            check(art.snapshot()==before && art.undo() && art.selection_mask()->alpha==soft.alpha &&
                  art.redo() && art.selection_mask()->alpha==want.alpha,"refinement history is not exact");
        }
    }
    const auto full=square(0,0,7,7);
    const auto stable=reference(full,SelectionRefinement::Smooth,1);
    check(art.apply_selection_mask(stable) && art.apply_selection_mask(input) && art.undo() && art.can_redo(),
          "cannot prepare no-op history fixture");
    check(art.refine_selection(SelectionRefinement::Smooth,1) && art.selection_mask()->alpha==stable.alpha &&
          art.can_redo() && art.redo() && art.selection_mask()->alpha==input.alpha,
          "an unchanged refinement discarded redo or changed the selection");

    Document constrained; constrained.extent={9000,9000};
    constrained.assets.emplace_back(RasterAsset{"tiny",makeRasterLayer(1,1,0xffffffffU)});
    constrained.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"tiny"}});
    Artwork limited(dir.path(),512 * 1024);
    check(limited.replace(std::move(constrained)) && limited.set_selection(SelectionGeometry::Rectangle,{200,200},{204,204},
          MaskOperation::Replace,{.antialias=false,.feather=0}),"cannot prepare limited selection");
    const auto handle=limited.tiled_selection_handle(); const auto before=limited.snapshot();
    check(!limited.refine_selection(SelectionRefinement::Border,200) &&
          !limited.refine_selection(SelectionRefinement::Smooth,100) &&
          limited.tiled_selection_handle()==handle && limited.snapshot()==before,
          "budget rejection changed selection or document");

    Document large; large.extent={9000,9000};
    large.assets.emplace_back(RasterAsset{"tiny",makeRasterLayer(1,1,0xffffffffU)});
    large.layers.emplace_back(StaticBitmapLayer{{"layer","Layer"},StaticSource{"tiny"}});
    Artwork tiled(dir.path());
    check(tiled.replace(std::move(large)) && tiled.set_selection(SelectionGeometry::Rectangle,{20,20},{24,24},
          MaskOperation::Replace,{.antialias=false,.feather=0}),"cannot prepare tiled selection");
    const auto original=tiled.tiled_selection_handle();
    check(original && tiled.refine_selection(SelectionRefinement::Border,2),"cannot border tiled selection");
    const auto bordered=tiled.tiled_selection_handle();
    check(bordered && bordered->coverage(19,21)==255 && bordered->coverage(20,21)==255 &&
          bordered->coverage(21,21)==0 && bordered->coverage(25,21)==0,
          "tiled border or halo is incorrect");
    check(tiled.undo() && tiled.tiled_selection_handle()->equivalent(*original) &&
          tiled.redo() && tiled.tiled_selection_handle()->equivalent(*bordered) && tiled.undo(),
          "tiled border history is not exact");
    check(tiled.refine_selection(SelectionRefinement::Smooth,1),"cannot smooth tiled selection");
    const auto smoothed=tiled.tiled_selection_handle();
    check(smoothed && smoothed->coverage(20,20)==0 && smoothed->coverage(21,20)==255 &&
          smoothed->coverage(21,21)==255 && tiled.undo() && tiled.tiled_selection_handle()->equivalent(*original),
          "tiled smooth or undo is incorrect");
    std::cout << "SELECTION_REFINEMENT_INTEGRATION_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }

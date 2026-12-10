#include "Artwork.h"
#include <Selection/SelectionNeighborhood.h>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {
// Orchestrate the stateless SDK operation over caller-owned input. The result
// owns its pixels; no document, history, file or shared state is accessible.
[[nodiscard]] RasterResult<RasterSelectionData> evaluate_refinement(
    SelectionRefinement operation, const RasterSelectionData& source,
    std::uint32_t pixels, const SelectionNeighborhoodBudget& budget)
{
    if (operation==SelectionRefinement::Border)
        return SelectionCenteredBorder{}.execute(source,pixels,budget);
    return SelectionMedianSmoother{}.execute(source,pixels,budget);
}
} // namespace
// Compute on a detached finite patch; the caller controls the Artwork lifetime
// and serializes access. No document pixels or file contents are modified.
bool Artwork::refine_selection(SelectionRefinement operation, std::uint32_t pixels)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if ((operation != SelectionRefinement::Border && operation != SelectionRefinement::Smooth) || pixels < 1 ||
        pixels > (operation == SelectionRefinement::Border ? 200U : 100U))
        return fail(operation == SelectionRefinement::Border ? "Border width must be a whole number from 1 to 200 pixels"
                                                           : "Smooth radius must be a whole number from 1 to 100 pixels");
    if (!selection_) return fail("Make a pixel selection before refining it");
    try {
        const auto origin=iiSharedCanvas::canvasOrigin(draft_);
        const auto extent=draft_.extent;
        if (extent.width<=0 || extent.height<=0) return fail("The canvas extent is unavailable");
        const auto left=std::int64_t(origin.x), top=std::int64_t(origin.y);
        const auto right=left+extent.width, bottom=top+extent.height;
        if (right>std::int64_t(std::numeric_limits<std::int32_t>::max())+1 ||
            bottom>std::int64_t(std::numeric_limits<std::int32_t>::max())+1)
            return fail("The canvas coordinates exceed the selection range");

        // A tiled result can extend by one neighborhood around its nonzero
        // bounds. A second halo supplies every input sample used by that result.
        // Clipping the input to the canvas makes the SDK's zero padding define
        // the true document boundary rather than an artificial tile boundary.
        const auto halo=operation==SelectionRefinement::Border ? std::int64_t((pixels+1)/2) : std::int64_t(pixels);
        auto x0=left,y0=top,x1=right,y1=bottom;
        if (selection_->tiled) {
            const auto bounds=selection_->tiled->nonzeroBounds();
            if (!bounds) return change_selection_value({});
            x0=std::max(left,std::int64_t(bounds->origin.x)-halo);
            y0=std::max(top,std::int64_t(bounds->origin.y)-halo);
            x1=std::min(right,std::int64_t(bounds->origin.x)+bounds->extent.width+halo);
            y1=std::min(bottom,std::int64_t(bounds->origin.y)+bounds->extent.height+halo);
        } else if (!selection_->dense || selection_->dense->extent!=extent ||
                   selection_->dense->alpha.size()!=std::size_t(extent.width)*std::size_t(extent.height)) {
            return fail("The pixel selection does not match the canvas");
        }
        if (x0>=x1 || y0>=y1) return change_selection_value({});
        const auto sx0=selection_->tiled ? std::max(left,x0-halo) : x0;
        const auto sy0=selection_->tiled ? std::max(top,y0-halo) : y0;
        const auto sx1=selection_->tiled ? std::min(right,x1+halo) : x1;
        const auto sy1=selection_->tiled ? std::min(bottom,y1+halo) : y1;
        const auto width=sx1-sx0,height=sy1-sy0;
        const auto count=std::uint64_t(width)*std::uint64_t(height);
        constexpr std::uint64_t max_pixels=64ULL*1024*1024;
        constexpr std::uint64_t max_operations=256ULL*1024*1024;
        const auto overhead=4096ULL+4ULL*std::uint64_t(std::max(width,height));
        if (width>16384 || height>16384 || count>max_pixels || history_budget_<=overhead ||
            count>(history_budget_-overhead)/6)
            return fail("Selection exceeds the refinement work budget");
        RasterSelectionData source{{{0,0},static_cast<int>(width),static_cast<int>(height)},
                                   std::vector<std::uint8_t>(std::size_t(count))};
        if (selection_->dense) source.alpha=selection_->dense->alpha;
        else for (std::int64_t y=0;y<height;++y) for (std::int64_t x=0;x<width;++x)
            source.alpha[std::size_t(y)*std::size_t(width)+std::size_t(x)]=
                selection_->tiled->coverage(static_cast<std::int32_t>(sx0+x),static_cast<std::int32_t>(sy0+y));
        const SelectionNeighborhoodBudget budget{max_pixels,max_operations,history_budget_};
        auto filtered=evaluate_refinement(operation,source,pixels,budget);
        if (!filtered) {
            if (filtered.error()==RasterOperationError::BudgetExceeded) return fail("Selection exceeds the refinement work budget");
            if (filtered.error()==RasterOperationError::AllocationFailure) return fail("Insufficient memory to refine the selection");
            return fail("Cannot refine the pixel selection");
        }
        const auto output_width=x1-x0,output_height=y1-y0;
        iiSharedCanvas::RasterMask output{{static_cast<std::int32_t>(output_width),static_cast<std::int32_t>(output_height)},
                                         std::vector<std::uint8_t>(std::size_t(output_width)*std::size_t(output_height))};
        bool any=false;
        for (std::int64_t y=0;y<output_height;++y) {
            const auto begin=std::size_t(y+y0-sy0)*std::size_t(width)+std::size_t(x0-sx0);
            const auto dest=std::size_t(y)*std::size_t(output_width);
            std::copy_n(filtered->alpha.begin()+begin,std::size_t(output_width),output.alpha.begin()+dest);
            any|=std::any_of(output.alpha.begin()+dest,output.alpha.begin()+dest+std::size_t(output_width),
                             [](std::uint8_t value){return value!=0;});
        }
        if (!any) return change_selection_value({});
        if (selection_->tiled) {
            auto result=iiSharedCanvas::TiledMask::fromRaster({origin,extent},
                {static_cast<std::int32_t>(x0),static_cast<std::int32_t>(y0)},output);
            if (!result) return fail(result.error);
            return combine_tiled_selection(std::move(*result),iiSharedCanvas::MaskOperation::Replace);
        }
        return change_selection(std::make_shared<iiSharedCanvas::RasterMask>(std::move(output)));
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to refine the selection");
    } catch (const std::length_error&) {
        return fail("Selection exceeds the refinement work budget");
    }
}
} // namespace congregation::native

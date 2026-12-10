#include "Artwork.h"
#include <Selection/SelectionOperations.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace congregation::native {
bool Artwork::resize_selection(SelectionResize operation, std::uint32_t pixels)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if ((operation != SelectionResize::Expand && operation != SelectionResize::Contract) || pixels < 1 || pixels > 100)
        return fail("Selection distance must be a whole number from 1 to 100 pixels");
    if (!selection_) return fail("Make a pixel selection before resizing it");
    try {
        const auto origin=iiSharedCanvas::canvasOrigin(draft_);
        const auto extent=draft_.extent;
        if (extent.width <= 0 || extent.height <= 0) return fail("The canvas extent is unavailable");
        const auto left=std::int64_t(origin.x), top=std::int64_t(origin.y);
        const auto right=left+extent.width, bottom=top+extent.height;
        auto x0=left, y0=top, x1=right, y1=bottom;
        if (selection_->tiled) {
            const auto bounds=selection_->tiled->nonzeroBounds();
            if (!bounds) return change_selection_value({});
            const auto halo=operation==SelectionResize::Expand ? std::int64_t(pixels) : 0;
            x0=std::max(left,std::int64_t(bounds->origin.x)-halo);
            y0=std::max(top,std::int64_t(bounds->origin.y)-halo);
            x1=std::min(right,std::int64_t(bounds->origin.x)+bounds->extent.width+halo);
            y1=std::min(bottom,std::int64_t(bounds->origin.y)+bounds->extent.height+halo);
        } else if (!selection_->dense || selection_->dense->extent != extent ||
                   selection_->dense->alpha.size() != std::size_t(extent.width)*std::size_t(extent.height)) {
            return fail("The pixel selection does not match the canvas");
        }
        if (x0>=x1 || y0>=y1) return change_selection_value({});

        // Evaluate a detached finite patch with a halo. Clamping only at the
        // document boundary keeps an existing selection edge on that boundary
        // fixed during contraction. The SDK kernel remains zero-padded beyond
        // this halo, which can never affect the published center region.
        const auto width=x1-x0, height=y1-y0, padding=std::int64_t(pixels);
        const auto padded_width=width+2*padding, padded_height=height+2*padding;
        constexpr std::uint64_t max_samples=64ULL*1024*1024;
        constexpr std::uint64_t bytes_per_sample=5;
        if (padded_width>16384 || padded_height>16384 ||
            std::uint64_t(padded_width)*std::uint64_t(padded_height)>max_samples ||
            std::uint64_t(padded_width)*std::uint64_t(padded_height)>history_budget_/bytes_per_sample)
            return fail("Selection exceeds the resize work budget");
        const auto padded_count=std::size_t(padded_width)*std::size_t(padded_height);
        RasterSelectionData source{{{0,0},static_cast<int>(padded_width),static_cast<int>(padded_height)},
                                   std::vector<std::uint8_t>(padded_count)};
        for (std::int64_t y=0;y<padded_height;++y) {
            const auto sample_y=std::clamp(y0+y-padding,top,bottom-1);
            for (std::int64_t x=0;x<padded_width;++x) {
                const auto sample_x=std::clamp(x0+x-padding,left,right-1);
                const auto value=selection_->tiled
                    ? selection_->tiled->coverage(static_cast<std::int32_t>(sample_x),static_cast<std::int32_t>(sample_y))
                    : selection_->dense->alpha[std::size_t(sample_y-top)*std::size_t(extent.width)+std::size_t(sample_x-left)];
                source.alpha[std::size_t(y)*std::size_t(padded_width)+std::size_t(x)]=value;
            }
        }
        const auto kind=operation==SelectionResize::Expand ? SelectionMorphologyKind::Grow : SelectionMorphologyKind::Shrink;
        auto filtered=SelectionMorphology{}.execute(source,kind,pixels);
        if (!filtered) return fail("Cannot resize the pixel selection");
        iiSharedCanvas::RasterMask output{{static_cast<std::int32_t>(width),static_cast<std::int32_t>(height)},
                                         std::vector<std::uint8_t>(std::size_t(width)*std::size_t(height))};
        bool any=false;
        for (std::int64_t y=0;y<height;++y) {
            const auto source_start=std::size_t(y+padding)*std::size_t(padded_width)+std::size_t(padding);
            const auto dest_start=std::size_t(y)*std::size_t(width);
            std::copy_n(filtered->alpha.begin()+source_start,std::size_t(width),output.alpha.begin()+dest_start);
            any |= std::any_of(output.alpha.begin()+dest_start,output.alpha.begin()+dest_start+std::size_t(width),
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
        return fail("Insufficient memory to resize the selection");
    }
}
} // namespace congregation::native

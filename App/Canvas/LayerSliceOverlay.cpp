#include "LayerSliceOverlay.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
std::expected<std::vector<SliceOverlayLine>,std::string_view>
make_slice_overlay(const SliceOverlayRequest& request) {
    if (!std::isfinite(request.x) || !std::isfinite(request.y) ||
        !std::isfinite(request.width) || !std::isfinite(request.height) ||
        !std::isfinite(request.scale_x) || !std::isfinite(request.scale_y) ||
        request.width<=0 || request.height<=0 || request.scale_x<=0 || request.scale_y<=0)
        return std::unexpected("Invalid slice overlay viewport");
    const auto explicit_count=request.slices.layers.size(), automatic_count=request.slices.automatic.size();
    if (explicit_count>std::numeric_limits<std::size_t>::max()-automatic_count ||
        explicit_count+automatic_count>request.maximum_lines/4)
        return std::unexpected("Slice overlay exceeds its line allowance");
    try {
        std::vector<SliceOverlayLine> lines;
        lines.reserve((explicit_count+automatic_count)*4);
        const auto add=[&](const iiSharedCanvas::CanvasRegion& region,bool automatic) {
            if (region.extent.width<=0 || region.extent.height<=0) return false;
            const auto right=std::int64_t(region.origin.x)+region.extent.width;
            const auto bottom=std::int64_t(region.origin.y)+region.extent.height;
            double x1=request.x+double(region.origin.x)*request.scale_x;
            double x2=request.x+double(right)*request.scale_x;
            const double y1=request.y+double(region.origin.y)*request.scale_y;
            const double y2=request.y+double(bottom)*request.scale_y;
            if (request.flipped) { x1=request.width-x1; x2=request.width-x2; }
            if (!std::isfinite(x1)||!std::isfinite(x2)||!std::isfinite(y1)||!std::isfinite(y2)) return false;
            const double left=std::min(x1,x2), right_screen=std::max(x1,x2);
            const double start_x=std::max(0.0,left), end_x=std::min(request.width,right_screen);
            const double start_y=std::max(0.0,y1), end_y=std::min(request.height,y2);
            if (start_x<end_x && y1>=0 && y1<=request.height) lines.push_back({start_x,y1,end_x,y1,automatic});
            if (start_x<end_x && y2>=0 && y2<=request.height) lines.push_back({start_x,y2,end_x,y2,automatic});
            if (start_y<end_y && left>=0 && left<=request.width) lines.push_back({left,start_y,left,end_y,automatic});
            if (start_y<end_y && right_screen>=0 && right_screen<=request.width)
                lines.push_back({right_screen,start_y,right_screen,end_y,automatic});
            return true;
        };
        for (const auto& slice:request.slices.layers)
            if (!add(slice.bounds,false)) return std::unexpected("Invalid slice overlay bounds");
        for (const auto& slice:request.slices.automatic)
            if (!add(slice,true)) return std::unexpected("Invalid automatic slice bounds");
        return lines;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory for slice outlines"); }
      catch (const std::length_error&) { return std::unexpected("Slice outlines exceed the container limit"); }
}
} // namespace congregation::native

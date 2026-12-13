#include "SequenceOpticalFlow.h"

#include <Video/OpticalFlow.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace congregation::native {

std::expected<RasterLayer,std::string>
interpolate_sequence_optical_flow(const RasterLayer& lower,
    const RasterLayer& upper,double phase,const SequenceOpticalFlowPolicy& policy,
    std::size_t& remaining_pixels,std::uint64_t& remaining_comparisons,
    const std::function<bool()>& cancelled) {
    using namespace iiSharedCanvas;
    if (lower.width<=0 || lower.height<=0 || upper.width!=lower.width || upper.height!=lower.height ||
        !std::isfinite(phase) || phase<0 || phase>1 || policy.search_radius>64 || policy.patch_radius>16 ||
        !policy.strip_rows || !policy.maximum_comparisons)
        return std::unexpected("Invalid sequence optical-flow input or policy");
    const auto width=std::size_t(lower.width),height=std::size_t(lower.height);
    if (width>std::numeric_limits<std::size_t>::max()/height || lower.pixels.size()!=width*height ||
        upper.pixels.size()!=lower.pixels.size())
        return std::unexpected("Sequence optical-flow frame dimensions disagree");
    const auto count=lower.pixels.size();
    const auto halo=std::size_t(policy.search_radius)+std::size_t(policy.patch_radius);
    const auto strip=std::min<std::size_t>(policy.strip_rows,height);
    const auto tile_height=std::min(height,strip+std::min(height,halo*2));
    const auto tile_pixels=width*tile_height;
    // Dense forward/backward vectors occupy eight 32-bit pixel units per
    // point, the result one, and a strip's two inputs plus two fields ten.
    if (count>remaining_pixels/9 || tile_pixels>(remaining_pixels-count*9)/10)
        return std::unexpected("Sequence optical-flow fields exceed the composition memory budget");
    remaining_pixels-=count*9+tile_pixels*10;
    const std::uint64_t side=std::uint64_t(policy.search_radius)*2+1;
    const std::uint64_t patch=std::uint64_t(policy.patch_radius)*2+1;
    const std::uint64_t comparisons_per_pixel=side*side*patch*patch*2;
    try {
        OpticalFlowPair flow;
        flow.forward.width=flow.backward.width=lower.width;
        flow.forward.height=flow.backward.height=lower.height;
        flow.forward.vectors.resize(count);flow.backward.vectors.resize(count);
        for (std::size_t first=0;first<height;) {
            if (cancelled && cancelled()) return std::unexpected("Sequence optical flow was cancelled");
            const auto end=first+std::min(strip,height-first);
            const auto begin_with_halo=first>halo ? first-halo : 0;
            const auto end_with_halo=end+std::min(halo,height-end);
            const auto rows=end_with_halo-begin_with_halo;
            const auto pixels=width*rows;
            if (pixels>remaining_comparisons/comparisons_per_pixel)
                return std::unexpected("Sequence optical-flow comparison budget exceeded");
            remaining_comparisons-=std::uint64_t(pixels)*comparisons_per_pixel;
            const auto offset=begin_with_halo*width;
            RasterLayer a{lower.width,std::int32_t(rows),{}},b{upper.width,std::int32_t(rows),{}};
            a.pixels.assign(lower.pixels.begin()+offset,lower.pixels.begin()+offset+pixels);
            b.pixels.assign(upper.pixels.begin()+offset,upper.pixels.begin()+offset+pixels);
            OpticalFlowOptions options;
            options.searchRadius=policy.search_radius;options.patchRadius=policy.patch_radius;
            options.maximumPixels=pixels;options.maximumComparisons=std::uint64_t(pixels)*comparisons_per_pixel;
            auto estimated=OpticalFlowEstimator{}(a,b,options);
            if (!estimated.ok()) return std::unexpected(estimated.error);
            const auto input=(first-begin_with_halo)*width,output=first*width,n=(end-first)*width;
            std::copy_n(estimated.flow.forward.vectors.begin()+input,n,flow.forward.vectors.begin()+output);
            std::copy_n(estimated.flow.backward.vectors.begin()+input,n,flow.backward.vectors.begin()+output);
            first=end;
        }
        if (cancelled && cancelled()) return std::unexpected("Sequence optical flow was cancelled");
        auto output=OpticalFlowInterpolator{}(lower,upper,flow,phase,count);
        if (!output.ok()) return std::unexpected(output.error);
        if (cancelled && cancelled()) return std::unexpected("Sequence optical flow was cancelled");
        return std::move(output.pixels);
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory for sequence optical flow");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot interpolate sequence optical flow: ")+error.what());
    }
}

} // namespace congregation::native

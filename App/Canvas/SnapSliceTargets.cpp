#include "SnapSliceTargets.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
std::expected<SnapLayerTargets,std::string>
collect_snap_slice_targets(const SnapSliceTargetRequest& request) {
    using namespace iiSharedCanvas;
    if (request.excluded_layer_ids.size()>request.budget.maximum_slices)
        return std::unexpected("Moving layer count exceeds its slice snap allowance");
    try {
        const auto layout=derive_layer_slices(request.document,request.budget,request.excluded_layer_ids);
        if (!layout) return std::unexpected(layout.error());
        std::vector<CanvasRegion> retained;
        retained.reserve(layout->layers.size());
        for (const auto& slice:layout->layers) retained.push_back(slice.bounds);
        const auto& automatic=layout->automatic;
        if (retained.size()>std::numeric_limits<std::size_t>::max()-automatic.size())
            return std::unexpected("Slice snap target count exceeds the platform range");
        const auto count=retained.size()+automatic.size();
        if (count>request.budget.maximum_layout_work/2 || count>std::numeric_limits<std::size_t>::max()/2)
            return std::unexpected("Slice snap targets exceed their work allowance");
        SnapLayerTargets result; result.x.reserve(count*2); result.y.reserve(count*2);
        const auto add=[&](const CanvasRegion& region) {
            result.x.push_back(double(region.origin.x));
            result.x.push_back(double(std::int64_t(region.origin.x)+region.extent.width));
            result.y.push_back(double(region.origin.y));
            result.y.push_back(double(std::int64_t(region.origin.y)+region.extent.height));
        };
        for (const auto& region:retained) add(region);
        for (const auto& region:automatic) add(region);
        return result;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to prepare slice snap targets"); }
      catch (const std::length_error&) { return std::unexpected("Slice snap targets exceed the container limit"); }
}
} // namespace congregation::native

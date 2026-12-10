#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>

namespace congregation::native {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
// All inputs are borrowed only for this synchronous calculation. The caller
// owns publication and supplies limits for geometry, output and retained data.
// Existing masks must be enabled: one result cannot retain two independent
// enabled states. A failed proposal never changes the source document.
struct GroupVectorMaskRasterizationRequest final {
    const iiSharedCanvas::LayerMask& vector_mask;
    const iiSharedCanvas::VectorAsset& source;
    const iiSharedCanvas::LayerGroupMask* existing_mask;
    std::size_t maximum_pixels;
    std::uint64_t maximum_work;
    std::size_t maximum_history_bytes;
};

// Rasterize the vector by itself or composite it with the existing group
// mask. The result is an independently owned, document-space sparse mask.
// Feather and both transforms are evaluated by the normal frame compositor.
// A coverage field whose outside value cannot be represented by one group
// mask is rejected instead of silently changing off-document content.
[[nodiscard]] std::expected<iiSharedCanvas::LayerGroupMask,std::string>
prepare_group_vector_mask_rasterization(const GroupVectorMaskRasterizationRequest&);
#endif
} // namespace congregation::native

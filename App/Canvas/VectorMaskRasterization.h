#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {

// All inputs are borrowed synchronously; the caller serializes access and
// retains their lifetime. Budgets cover the complete batch, including shared
// masks selected more than once. Failure returns no partial proposal.
struct VectorMaskRasterizationRequest final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> layer_ids;
    std::size_t maximum_pixels;
    std::size_t maximum_work;
    std::size_t maximum_history_bytes;
};

// Detached pixels and metadata belong to the result. The owner replaces the
// source identity at publication and keeps existing masks in their order.
struct RasterizedVectorMask final {
    std::string layer_id;
    std::string source_asset;
    iiSharedCanvas::LayerMask mask;
    ::RasterLayer pixels;
    bool append_to_stack = false;
};

// This pure preparation neither publishes a document nor retains pointers.
// Geometry, resources and all selected layers must be valid for success.
[[nodiscard]] std::expected<std::vector<RasterizedVectorMask>, std::string>
prepare_vector_mask_rasterization(const VectorMaskRasterizationRequest& request);

} // namespace congregation::native

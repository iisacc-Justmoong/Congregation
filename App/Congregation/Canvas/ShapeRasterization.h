#pragma once

#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {

// Borrowed inputs are read synchronously and never retained. The caller owns
// the document and ensures it is not modified during this bounded operation.
// Both budgets cover the whole request; failure produces no partial proposal.
struct ShapeRasterizationRequest final {
    const iiSharedCanvas::Document& document;
    std::span<const std::string> layer_ids;
    std::size_t maximum_pixels;
    std::size_t maximum_work;
};

// The detached pixels belong to the result. Horizontal and vertical density
// map their pixel grid back into the original vector's local coordinate space.
// No selection, relationship, asset, document or history is modified.
struct RasterizedShape final {
    std::string layer_id;
    ::RasterLayer pixels;
    double density_x = 1;
    double density_y = 1;
};

// Preparation is a pure synchronous operation: it touches only borrowed
// document data and returns either a complete owned batch or an error.
// Publication and concurrent access are the caller's responsibility.
[[nodiscard]] std::expected<std::vector<RasterizedShape>, std::string>
prepare_shape_rasterization(const ShapeRasterizationRequest& request);

} // namespace congregation::native

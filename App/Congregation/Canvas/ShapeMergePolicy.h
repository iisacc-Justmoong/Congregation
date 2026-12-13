#pragma once
#include <Document/ShapeMerge.h>
#include <expected>
#include <string_view>

namespace congregation::native {
// Parse an externally supplied application resource. The result owns no
// resource handle and may be passed to an independently scheduled merge.
[[nodiscard]] std::expected<iiSharedCanvas::ShapeMergeLimits,std::string_view>
parse_shape_merge_policy(std::string_view);
} // namespace congregation::native

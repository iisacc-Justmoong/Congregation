#pragma once
#include "Scene3DBridge.h"
#include <expected>
#include <string>

namespace congregation::native {
// Verify each scene mesh is a closed, consistently oriented surface whose
// inward shells belong to enclosing solids. This topology check
// does not certify geometric self-intersection. Inputs remain caller-owned;
// supplied limits bound topology and memory without file or device access.
[[nodiscard]] std::expected<void,std::string>
validate_print_solid_inputs(const ii::visual::geometry::Scene&,const Scene3DWorkLimits&);
} // namespace congregation::native

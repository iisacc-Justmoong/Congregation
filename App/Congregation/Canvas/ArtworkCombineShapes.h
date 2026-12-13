#pragma once
#include <iiSharedCanvas>
#include <string>
#include <vector>

namespace congregation::native {
// Examine borrowed document rows without changing them. This structural
// preflight is shared by the menu and the edit; the owner separately checks
// interactive state and the operation validates geometry and work budgets.
// Allocation failure reports unavailable and never publishes a partial edit.
[[nodiscard]] bool can_combine_shape_layers(const iiSharedCanvas::Document&,
                                             const std::vector<std::string>&) noexcept;
}

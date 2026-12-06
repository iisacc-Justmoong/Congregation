#include <Canvas/SnapSolver.h>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

using namespace congregation::native;

// Test the detached public contract with caller-owned inputs; no window,
// native clipboard or application instance is created.
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const std::array x{5., 15., 25.};
    const std::array xt{30., 15.25};
    const std::array y{19.};
    const std::array yt{20.};
    SnapRequest request{true, false, 8, 100, {x, xt, {}, 2}, {y, yt, {}, 8}};
    auto result = SnapSolver{}.execute(request);
    require(result && result->matched_x && result->matched_y &&
                result->x == .25 && result->y == 1.,
            "Nearest targets or the inclusive screen-space threshold are incorrect");
    require(x[0] == 5. && xt[1] == 15.25, "The solver changed borrowed inputs");

    request.tolerance_pixels = 0.4;
    result = SnapSolver{}.execute(request);
    require(result && !result->matched_x && !result->matched_y && result->x == 0 && result->y == 0,
            "Targets beyond the threshold must not move either axis");

    const std::array tie_anchor{10.};
    const std::array tie_targets{9., 11.};
    request = {true, false, 8, 10, {tie_anchor, tie_targets, {}, 1}, {{}, {}, {}, 1}};
    result = SnapSolver{}.execute(request);
    require(result && result->matched_x && result->x == -1., "Equal distances must preserve input order");

    const std::array negative{-9.7};
    request = {true, false, 8, 10, {negative, {}, SnapGrid{0, 10}, 10}, {{}, {}, {}, 1}};
    result = SnapSolver{}.execute(request);
    require(result && result->matched_x && std::abs(result->x + .3) < 1e-12,
            "The grid must snap negative coordinates to the nearest visible line");

    request.enabled = false;
    request.horizontal.pixels_per_unit = 0;
    result = SnapSolver{}.execute(request);
    require(result && !result->matched_x && result->x == 0, "Disabled snapping must leave geometry untouched");
    request.enabled = true;
    request.temporarily_disabled = true;
    result = SnapSolver{}.execute(request);
    require(result && !result->matched_x && result->x == 0, "The temporary bypass must leave geometry untouched");

    request.temporarily_disabled = false;
    require(!SnapSolver{}.execute(request), "A zero screen scale must be rejected");
    request.horizontal.pixels_per_unit = 1;
    request.horizontal.grid = SnapGrid{0, 0};
    require(!SnapSolver{}.execute(request), "A zero grid interval must be rejected");
    const std::array invalid{std::numeric_limits<double>::quiet_NaN()};
    request.horizontal.grid.reset();
    request.horizontal.targets = invalid;
    require(!SnapSolver{}.execute(request), "Nonfinite target coordinates must be rejected");
    request.horizontal.targets = tie_targets;
    request.maximum_comparisons = 1;
    require(!SnapSolver{}.execute(request), "The comparison budget must be enforced before planning");
}

#include <Timeline/TimelineSnap.h>
#include <array>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}
int main() {
    const auto end = double(std::numeric_limits<int>::max());
    const std::array targets{0.0, end - 200000.0, end + 100.0, 4294967295.0};
    const auto available = timeline_snap_targets_within(targets, end);
    require(available.size() == 2 && available.back() == end - 200000.0,
            "Unreachable timeline boundaries must not be snap targets");
    const auto result = resolve_timeline_snap({true, end - 50000.0, .00001, 8.0,
                                                available, available.size()});
    require(result && result->matched && result->position == end - 200000.0,
            "The nearest representable boundary must win over an unreachable one");
    require(timeline_snap_targets_within(targets, std::numeric_limits<double>::quiet_NaN()).empty(),
            "An invalid view boundary must never grant snap targets");
}

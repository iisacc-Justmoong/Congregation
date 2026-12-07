#include <Timeline/TimelineGap.h>
#include <Timeline/TimelineModel.h>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
using iiSharedCanvas::FrameIndex;

namespace {
// The caller owns the timeline. A failed seek must never alter that state.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    TimelineModel timeline;
    timeline.set_rate(30.0);
    timeline.set_duration(86400.0);
    timeline.scrub(86399.0);
    const auto before = timeline.state.get();

    const auto inside = timeline_gap_seek_time(120, 30.0, 86400.0);
    require(inside && *inside == 4.0, "A representable gap must resolve to its exact frame time");
    require(timeline.scrub(*inside) && timeline.frame() == 120,
            "A valid resolved gap must move the playhead to the selected frame");
    timeline.scrub(double(before.frame) / before.rate);
    const auto outside = timeline_gap_seek_time(2592001, 30.0, 86400.0);
    require(!outside && timeline.state.get() == before,
            "A gap beyond the displayed duration must fail without moving the playhead");
    const auto fractional = timeline_gap_seek_time(1234567, 24000.0 / 1001.0, 86400.0);
    require(fractional && std::llround(*fractional * (24000.0 / 1001.0)) == 1234567,
            "Fractional frame rates must round-trip the requested frame");
    require(!timeline_gap_seek_time(static_cast<FrameIndex>(std::numeric_limits<int>::max()) + 1U,
                                   30.0, 1000000000.0),
            "A frame outside the playhead's signed range must be rejected");
    require(!timeline_gap_seek_time(1, 0.0, 1.0) &&
            !timeline_gap_seek_time(1, std::numeric_limits<double>::infinity(), 1.0) &&
            !timeline_gap_seek_time(1, 30.0, std::numeric_limits<double>::quiet_NaN()) &&
            !timeline_gap_seek_time(1, 30.0, -1.0),
            "Invalid view timing must be rejected");
}

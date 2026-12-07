#include <Timeline/DocumentFrame.h>
#include <Timeline/TimelineModel.h>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

using namespace congregation::native;

namespace {
// A test owns its timeline state and supplies all timing values explicitly.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    TimelineModel timeline;
    timeline.set_rate(30.0);
    timeline.set_duration(90000.0);
    require(timeline.state.get().duration == 90000.0,
            "A representable timeline must not be truncated to 24 hours");
    require(timeline.scrub(86401.0) && timeline.frame() == 2592030,
            "A playhead must seek beyond 24 hours to the requested frame");
    timeline.set_rate(24000.0 / 1001.0);
    require(std::abs(timeline.seconds() - 86401.0) <= 1.0 / timeline.state.get().rate,
            "Changing a fractional frame rate must retain the playhead time");
    require(TimelineModel::format_time(8640000.0) == "144000:00.000",
            "Long timeline formatting must not stop at its old arbitrary limit");

    timeline.set_rate(30.0);
    timeline.set_duration(1e20);
    require(timeline.scrub(1e20) && timeline.frame() == std::numeric_limits<int>::max(),
            "A large duration must clamp at the representable playhead frame");
    timeline.advance(1);
    require(timeline.frame() == 0, "Advancing from the last frame must wrap without overflow");
    timeline.advance(-1);
    require(timeline.frame() == std::numeric_limits<int>::max(),
            "Stepping backward from zero must wrap without overflow");
    timeline.advance(std::numeric_limits<int>::min());
    require(timeline.frame() == std::numeric_limits<int>::max(),
            "A large negative step must use safe modular arithmetic");
    timeline.set_duration(-1.0);
    require(timeline.frame() == 1 && timeline.state.get().duration == 1.0 / 30.0,
            "A finite negative duration must clamp to one frame");
    const auto saved = timeline.state.get();
    timeline.set_duration(std::numeric_limits<double>::quiet_NaN());
    timeline.set_rate(std::numeric_limits<double>::infinity());
    require(timeline.state.get() == saved, "Invalid timing must leave the caller's state intact");
    require(displayed_document_frame(123, std::numeric_limits<std::uint32_t>::max()) == 123,
            "A large unsigned document length must not corrupt a representable frame");
}

#include "TimelineModel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
namespace congregation::native
{
namespace
{
// The view stores frames in an int. Keep one frame available and bound the
// duration by that representation, rather than by an arbitrary clock time.
double timeline_duration(double seconds, double rate)
{
    const auto first = 1. / rate;
    auto maximum = double(std::numeric_limits<int>::max()) / rate;
    if (!std::isfinite(maximum)) maximum = std::numeric_limits<double>::max();
    return std::clamp(seconds, first, maximum);
}

// Callers validate timing first. Saturating before rounding keeps conversions
// defined even when floating-point arithmetic reaches the frame type's edge.
int timeline_frame(double seconds, double rate)
{
    const auto value = seconds * rate;
    if (!std::isfinite(value)) return std::numeric_limits<int>::max();
    return int(std::llround(std::clamp(value, 0., double(std::numeric_limits<int>::max()))));
}
}

std::string TimelineModel::format_time(double value)
{
    if (!std::isfinite(value))
        value = 0;
    const auto maximum = double(std::numeric_limits<long long>::max() / 1000 - 1);
    auto ms = std::llround(std::clamp(value, 0., maximum) * 1000);
    char text[40];
    std::snprintf(text, sizeof(text), "%02lld:%02lld.%03lld", ms / 60000, ms / 1000 % 60,
                  ms % 1000);
    return text;
}
bool TimelineModel::scrub(double seconds)
{
    if (!std::isfinite(seconds))
        return false;
    auto next = state.get();
    const auto f = timeline_frame(std::clamp(seconds, 0., next.duration), next.rate);
    if (f == next.frame)
        return false;
    next.frame = f;
    state.set(next);
    return true;
}
void TimelineModel::set_rate(double rate)
{
    if (!std::isfinite(rate) || rate <= 0 || !std::isfinite(1. / rate))
        return;
    auto next = state.get();
    const auto time = seconds();
    next.rate = std::min(rate, 240.);
    next.duration = timeline_duration(next.duration, next.rate);
    next.frame = timeline_frame(std::min(time, next.duration), next.rate);
    state.set(next);
}
void TimelineModel::set_duration(double duration)
{
    if (!std::isfinite(duration))
        return;
    auto next = state.get();
    next.duration = timeline_duration(duration, next.rate);
    next.frame = std::min(next.frame, timeline_frame(next.duration, next.rate));
    state.set(next);
}
void TimelineModel::playing(bool play)
{
    auto next = state.get();
    next.playing = play;
    state.set(next);
}
void TimelineModel::advance(int count)
{
    auto next = state.get();
    const auto end = std::int64_t(timeline_frame(next.duration, next.rate));
    const auto span = end + 1;
    auto frame = (std::int64_t(next.frame) + std::int64_t(count)) % span;
    if (frame < 0) frame += span;
    next.frame = int(frame);
    state.set(next);
}
bool TimelineModel::set_zoom(double value)
{
    if (!std::isfinite(value))
        return false;
    const auto next = std::clamp(value, 1.0, 8.0);
    if (next == zoom.get())
        return false;
    zoom.set(next);
    return true;
}
} // namespace congregation::native

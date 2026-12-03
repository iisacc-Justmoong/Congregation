#pragma once
#include <iiSDKCore>
#include <string>
namespace congregation::native
{
struct TimelinePosition final
{
    int frame = 24;
    double rate = 24;
    double duration = 2;
    bool playing = false;
    friend bool operator==(const TimelinePosition&, const TimelinePosition&) = default;
};
class TimelineModel final
{
  public:
    [[nodiscard]] int frame() const { return state.get().frame; }
    [[nodiscard]] double seconds() const { return double(frame()) / state.get().rate; }
    [[nodiscard]] std::string time_text() const { return format_time(seconds()); }
    [[nodiscard]] static std::string format_time(double);
    bool scrub(double seconds);
    // Keep the playhead time when the frames-per-second value changes.
    void set_rate(double);
    void set_duration(double);
    void playing(bool);
    void advance(int frames = 1);
    // View-only scale shared by menu and slider. Finite values are clamped to
    // the slider's 1..8 range; false means no change or a non-finite request.
    // It has the same owner-thread requirement as the observable and does not
    // modify the document, playback time, or canvas viewport.
    bool set_zoom(double);
    ii::core::Observable<TimelinePosition> state{TimelinePosition{}};
    ii::core::Observable<double> zoom{1.0};
};
} // namespace congregation::native

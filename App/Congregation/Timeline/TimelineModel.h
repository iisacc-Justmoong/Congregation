#pragma once
#include <iiSDKCore>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>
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
// Caption track visibility changes timeline rows only, never rendered media.
enum class CaptionTrackVisibility { all, hidden, targeted };
// This pure presentation policy has no authority over track content or render
// state. The caller identifies the single active caption track explicitly.
[[nodiscard]] constexpr bool caption_track_visible(CaptionTrackVisibility mode,bool active) noexcept {
    return mode==CaptionTrackVisibility::all || (mode==CaptionTrackVisibility::targeted && active);
}

// Selection and view preferences are owned per window. IDs refer only to the
// active sequence; the application reconciles them whenever its document or
// project revision changes. No media, document or history is owned here.
struct SequenceWindowState final {
    bool active=false,linked_selection=true,selection_follows_playhead=false,show_through_edits=false,first_track_is_bottom=true;
    bool audio_preparing=false;
    CaptionTrackVisibility caption_visibility=CaptionTrackVisibility::all;
    std::string sequence_id,active_caption_track_id;
    std::vector<std::string> selected_clip_ids,target_track_ids;
    std::size_t maximum_items=0;
    friend bool operator==(const SequenceWindowState&,const SequenceWindowState&)=default;
};

// Owner-approved drag feedback contains presentation values only. The view
// never receives a project or authority to publish an edit.
struct SequenceMovePreview final {
    double delta_frames=0;
    std::optional<double> snapped_frame;
    // Owned pairs of source and destination track identities; absent pairs
    // retain their source row. The view uses them only to draw the preview.
    std::vector<std::pair<std::string,std::string>> track_destinations;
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
    // A window-owned view preference, independent of canvas snapping and
    // document history. The owner thread serializes menu and button changes.
    ii::core::Observable<bool> snap_enabled{false};
    ii::core::Observable<SequenceWindowState> sequence{SequenceWindowState{}};
};
} // namespace congregation::native

#include <Timeline/TimelineGap.h>
#include <iiSharedCanvas>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

// All documents and target identities are owned by this headless test; the
// planner may only borrow them for the duration of one call.
static void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() {
    Document document;
    document.timeline.frameCount = 20;
    document.assets.emplace_back(VideoAsset{"movie", {24, 1}, {makeRasterLayer(2, 2, 0xff000000)}});
    VideoLayer a{{"a", "First video"}, StaticSource{"movie"}};
    a.properties.frameRange = LayerFrameRange{2, 4};
    VideoLayer b{{"b", "Hidden video"}, StaticSource{"movie"}};
    b.properties.frameRange = LayerFrameRange{9, 11};
    b.properties.visible = false;
    DynamicBitmapLayer c{{"c", "Animated"}, KeyframedSource{{4}}};
    c.properties.frameRange = LayerFrameRange{4, 8};
    document.layers = {a, b, c};
    AudioTrackLayer audio;
    audio.id = "audio";
    audio.muted = true;
    audio.clips.push_back({"clip", "Sound", "asset", 14, 2});
    document.audioTracks.push_back(audio);

    const auto find = [&](FrameIndex frame, TimelineGapScope scope,
                          TimelineGapDirection direction, const std::vector<std::string>& tracks,
                          std::size_t budget = 128) {
        return TimelineGapNavigator{}.execute({document, tracks, frame, scope, direction, budget});
    };
    const std::vector<std::string> none;
    auto result = find(2, TimelineGapScope::sequence, TimelineGapDirection::next, none);
    require(result && *result == std::optional<FrameIndex>{12},
            "Sequence navigation must find the gap across all visual and audio tracks");
    result = find(12, TimelineGapScope::sequence, TimelineGapDirection::next, none);
    require(result && *result == std::optional<FrameIndex>{16},
            "A gap at the current frame must not be visited twice");
    result = find(20, TimelineGapScope::sequence, TimelineGapDirection::previous, none);
    require(result && *result == std::optional<FrameIndex>{16},
            "Backward navigation from the end must find the final gap");
    result = find(13, TimelineGapScope::sequence, TimelineGapDirection::previous, none);
    require(result && *result == std::optional<FrameIndex>{12},
            "Backward navigation inside a gap must find its first frame");
    result = find(16, TimelineGapScope::sequence, TimelineGapDirection::next, none);
    require(result && !*result, "Navigation must not wrap past the last gap");

    const std::vector<std::string> first{"a"};
    result = find(2, TimelineGapScope::tracks, TimelineGapDirection::next, first);
    require(result && *result == std::optional<FrameIndex>{5},
            "A selected track must be queried independently of other tracks");
    const std::vector<std::string> second{"b"};
    result = find(2, TimelineGapScope::tracks, TimelineGapDirection::next, second);
    require(result && *result == std::optional<FrameIndex>{12},
            "Hidden track content must still occupy its timeline interval");
    const std::vector<std::string> both{"a", "b"};
    result = find(4, TimelineGapScope::tracks, TimelineGapDirection::next, both);
    require(result && *result == std::optional<FrameIndex>{5},
            "Multiple selected tracks must choose the nearest available gap");
    const std::vector<std::string> sound{"audio"};
    result = find(14, TimelineGapScope::tracks, TimelineGapDirection::next, sound);
    require(result && *result == std::optional<FrameIndex>{16},
            "A muted audio clip must still occupy its timeline interval");
    require(!find(0, TimelineGapScope::tracks, TimelineGapDirection::next, none),
            "Track navigation requires an explicit target");
    const std::vector<std::string> unknown{"missing"};
    require(!find(0, TimelineGapScope::tracks, TimelineGapDirection::next, unknown),
            "Unknown target identities must be rejected");
    require(!find(21, TimelineGapScope::sequence, TimelineGapDirection::next, none),
            "A playhead beyond the end must be rejected");
    require(!find(0, TimelineGapScope::sequence, TimelineGapDirection::next, none, 2),
            "The caller's work budget must be enforced");

    Document invalid = document;
    std::get<VideoLayer>(invalid.layers.front()).properties.frameRange = LayerFrameRange{18, 20};
    require(!TimelineGapNavigator{}.execute({invalid, none, 0, TimelineGapScope::sequence,
                                            TimelineGapDirection::next, 128}),
            "An invalid exposure must not produce a partial result");
    Document still;
    still.timeline.frameCount = 20;
    still.assets.emplace_back(RasterAsset{"paint", makeRasterLayer(2, 2, 0xff000000)});
    still.layers.emplace_back(StaticBitmapLayer{{"still", "Still"}, StaticBitmapContent{"paint"}});
    result = TimelineGapNavigator{}.execute({still, none, 0, TimelineGapScope::sequence,
                                              TimelineGapDirection::next, 128});
    require(result && *result == std::optional<FrameIndex>{1},
            "A static layer must occupy its authored timeline cell");
    require(document.timeline.frameCount == 20 && document.audioTracks.front().clips.front().startFrame == 14 &&
            std::get<VideoLayer>(document.layers.front()).properties.frameRange == LayerFrameRange{2, 4},
            "Navigation must never mutate the borrowed document");
}

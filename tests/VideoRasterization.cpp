#include <Canvas/VideoRasterization.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document; document.extent = {8, 8}; document.timeline.frameCount = 6; document.timeline.frameRate = {24, 1};
    document.assets.emplace_back(VideoAsset{"video", {12, 1}, {makeRasterLayer(3, 2, 0xffff0000U),
                                                                makeRasterLayer(3, 2, 0xff0000ffU)}});
    VideoLayer first{{"first", "First"}, StaticSource{"video"}};
    first.properties.frameRange = LayerFrameRange{1, 5}; first.playback.endBehavior = VideoEndBehavior::Hold;
    first.properties.transform.translationX = 2;
    VideoLayer second{{"second", "Second"}, StaticSource{"video"}};
    second.properties.frameRange = LayerFrameRange{1, 5}; second.playback.endBehavior = VideoEndBehavior::Hold;
    document.layers.emplace_back(first); document.layers.emplace_back(second); return document;
}
}
int main() try {
    auto document = fixture(); const std::vector<std::string> both{"first", "second"};
    const auto before = encodeIisc(document); require(before.ok(), "Cannot encode fixture");
    auto prepared = prepare_video_rasterization({document, both, 3, 12, 96, 2, 2});
    require(prepared && prepared->size() == 2, "Valid video frames could not be prepared");
    for (const auto& result : *prepared)
        require(result.source_asset == "video" && result.pixels.width == 3 && result.pixels.height == 2 &&
                result.pixels.pixels == std::vector<std::uint32_t>(6, 0xff0000ffU), "The wrong video frame or pixels were prepared");
    const std::vector<std::string> one{"first"};
    auto red = prepare_video_rasterization({document, one, 1, 6, 72, 1, 2});
    auto hold = prepare_video_rasterization({document, one, 5, 6, 72, 1, 2});
    require(red && red->front().pixels.pixels[0] == 0xffff0000U && hold && hold->front().pixels.pixels[0] == 0xff0000ffU,
            "Video rate, source start, or held end was ignored");
    require(!prepare_video_rasterization({document, both, 0, 12, 96, 2, 2}) &&
            !prepare_video_rasterization({document, both, 3, 11, 96, 2, 2}) &&
            !prepare_video_rasterization({document, both, 3, 12, 95, 2, 2}) &&
            !prepare_video_rasterization({document, both, 3, 12, 96, 1, 2}) &&
            !prepare_video_rasterization({document, both, 3, 12, 96, 2, 1}), "Invalid frame or resource limit was accepted");
    const std::vector<std::string> duplicate{"first", "first"}, missing{"first", "missing"};
    require(!prepare_video_rasterization({document, duplicate, 3, 12, 96, 2, 2}) &&
            !prepare_video_rasterization({document, missing, 3, 12, 96, 2, 2}), "Duplicate or missing identities were accepted");
    auto locked = fixture(); require(locked.relations.locks.setLayer("second", LayerLock::All), "Cannot lock test layer");
    require(!prepare_video_rasterization({locked, both, 3, 12, 96, 2, 2}), "A locked member allowed partial preparation");
    auto malformed = fixture(); std::get<VideoAsset>(malformed.assets[0]).frames[0].pixels.pop_back();
    require(!prepare_video_rasterization({malformed, one, 1, 6, 72, 1, 2}), "Malformed source pixels were accepted");
    const auto after = encodeIisc(document);
    require(after.ok() && after.bytes == before.bytes, "Preparing a video frame changed the source document");
    std::cout << "VIDEO_RASTERIZATION_POLICY_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

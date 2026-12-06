#include <Canvas/VideoCachePolicy.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() try {
    Document doc; doc.extent = {4, 2}; doc.timeline.frameCount = 4;
    doc.timeline.frameRate = {24, 1};
    require(!video_cache_frame(doc, 0) && !video_cache_frame(doc, -1), "A still document has no video frame cache");
    doc.assets.emplace_back(VideoAsset{"video", {24, 1}, {makeRasterLayer(4, 2, 0xffff0000U),
                                                             makeRasterLayer(4, 2, 0xff0000ffU)}});
    VideoLayer layer{{"video-layer", "Video"}, StaticSource{"video"}};
    layer.properties.frameRange = LayerFrameRange{1, 2}; doc.layers.emplace_back(layer);
    require(!video_cache_frame(doc, 0) && video_cache_frame(doc, 1) && video_cache_frame(doc, 2) &&
            !video_cache_frame(doc, 3), "Only frames covered by video should be identified");
    doc.assets.emplace_back(LinkedCanvasAsset{"nested", {}, 0});
    require(video_cache_frame(doc, 0) && video_cache_frame(doc, 3) && !video_cache_frame(doc, -1),
            "A linked document must be conservatively treated as possible video");
    std::cout << "VIDEO_CACHE_POLICY_OK\n"; return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }

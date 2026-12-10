#include <Canvas/SnapLayerTargets.h>
#include <iiSharedCanvas>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// The fixture and its assets are owned by the test. A failed query may not
// publish a partial target list or mutate any of those inputs.
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 1e-8; }

Document fixture() {
    Document document;
    document.extent = {96, 96};
    document.timeline.frameCount = 3;
    auto first = makeRasterLayer(4, 2, 0);
    auto second = makeRasterLayer(4, 2, 0);
    for (int y = 0; y != 2; ++y) {
        first.pixels[std::size_t(y) * 4 + 1] = 0xff123456;
        first.pixels[std::size_t(y) * 4 + 2] = 0xff123456;
        second.pixels[std::size_t(y) * 4 + 3] = 0xffabcdef;
    }
    document.assets.emplace_back(RasterAsset{"first", std::move(first)});
    document.assets.emplace_back(RasterAsset{"second", std::move(second)});
    DynamicBitmapContent frames;
    frames.frameIndices = {1, 2};
    document.layers.emplace_back(DynamicBitmapLayer{{"animated", "Animated"}, std::move(frames)});
    document.frames = {{1, {{"animated", "first"}}}, {2, {{"animated", "second"}}}};

    LayerProperties motion{"motion", "Motion"};
    motion.transform.translationX = 10;
    motion.transform.translationY = 20;
    MotionValue start, end;
    end.position = {4, 2};
    motion.motion = {{0, start}, {2, end}};
    document.layers.emplace_back(StaticBitmapLayer{std::move(motion), StaticSource{"first"}});

    LayerProperties fade{"fade", "Fade"};
    fade.transform.translationX = 30;
    MotionValue invisible, visible;
    invisible.opacity = 0;
    fade.motion = {{0, invisible}, {2, visible}};
    document.layers.emplace_back(StaticBitmapLayer{std::move(fade), StaticSource{"first"}});
    return document;
}
} // namespace

int main() try {
    auto document = fixture();
    const std::vector<std::string> none;
    auto targets = collect_snap_layer_targets({document, 0, none, 128, 8});
    require(targets && targets->x == std::vector<double>({11, 13}) &&
                targets->y == std::vector<double>({20, 22}),
            "A future keyframe or an invisible animation contributed a target");
    targets = collect_snap_layer_targets({document, 1, none, 128, 8});
    require(targets && targets->x == std::vector<double>({1, 3, 13, 15, 31, 33}) &&
                targets->y == std::vector<double>({0, 2, 21, 23, 0, 2}),
            "The current bitmap keyframe or interpolated motion bounds were incorrect");
    targets = collect_snap_layer_targets({document, 2, none, 128, 8});
    require(targets && targets->x == std::vector<double>({3, 4, 15, 17, 31, 33}) &&
                targets->y == std::vector<double>({0, 2, 22, 24, 0, 2}),
            "A later frame did not use its own pixels and sampled position");

    const std::vector<std::string> excluded{"animated", "fade"};
    targets = collect_snap_layer_targets({document, 1, excluded, 128, 8});
    require(targets && targets->x == std::vector<double>({13, 15}),
            "Animated target exclusions were ignored");
    require(!collect_snap_layer_targets({document, 1, none, 7, 8}),
            "Animated sampling exceeded the caller's pixel budget");

    auto future = fixture();
    layerProperties(future.layers[0]).appearance.blendIf = BlendIf{};
    targets = collect_snap_layer_targets({future, 0, none, 128, 8});
    require(targets && targets->x == std::vector<double>({11, 13}),
            "A not-yet-visible animated layer blocked other snap targets");
    require(!collect_snap_layer_targets({future, 1, none, 128, 8}),
            "An active unmeasurable animated appearance was approximated");

    auto& motion = layerProperties(document.layers[1]);
    motion.motion[1].value.rotationDegrees = 90;
    targets = collect_snap_layer_targets({document, 2, excluded, 128, 8});
    require(targets && targets->x.size() == 2 && targets->y.size() == 2 &&
                near(targets->x[0], 12) && near(targets->x[1], 14) &&
                near(targets->y[0], 23) && near(targets->y[1], 25),
            "A sampled rotation did not transform the occupied pixel bounds");
    motion.motion[1].value.scale.x = 0;
    require(!collect_snap_layer_targets({document, 2, excluded, 128, 8}),
            "A singular sampled transform was accepted");

    auto missing = fixture();
    missing.frames[0].keyframes[0].assetId = "missing";
    require(!collect_snap_layer_targets({missing, 1, none, 128, 8}),
            "A missing animated asset was silently omitted");

    Document vectors;
    vectors.extent = {32, 32};
    vectors.timeline.frameCount = 3;
    VectorPath rectangle;
    rectangle.commands = {MoveTo{{0, 0}}, LineTo{{3, 0}}, LineTo{{3, 2}},
                          LineTo{{0, 2}}, ClosePath{}};
    rectangle.fill = SolidPaint{0xff123456};
    vectors.assets.emplace_back(VectorAsset{"rectangle", {3, 2}, {std::move(rectangle)}});
    DynamicVectorContent vector_frames;
    vector_frames.frameIndices = {1};
    vectors.layers.emplace_back(DynamicVectorLayer{{"vector", "Vector"}, std::move(vector_frames)});
    vectors.frames = {{1, {{"vector", "rectangle"}}}};
    targets = collect_snap_layer_targets({vectors, 0, none, 128, 8});
    require(targets && targets->x.empty(), "An absent vector keyframe contributed a target");
    targets = collect_snap_layer_targets({vectors, 2, none, 128, 8});
    require(targets && targets->x == std::vector<double>({0, 3}) &&
                targets->y == std::vector<double>({0, 2}),
            "A held animated vector was not measured");

    // Video frames are now measured explicitly. Verify the sampled frame,
    // translated occupied pixels and the transparent end of the source.
    auto video = fixture();
    video.timeline.frameRate = {24, 1};
    auto video_first = makeRasterLayer(2, 2, 0xffffffff);
    auto video_second = makeRasterLayer(2, 2, 0);
    video_second.pixels[3] = 0xffffffff;
    video.assets.emplace_back(VideoAsset{"video", {24, 1}, {video_first, video_second}});
    LayerProperties video_properties{"video-layer", "Video"};
    video_properties.transform.translationX = 40;
    video_properties.transform.translationY = 10;
    video.layers.emplace_back(VideoLayer{std::move(video_properties), StaticSource{"video"}});
    targets = collect_snap_layer_targets({video, 0, none, 128, 8});
    require(targets && targets->x == std::vector<double>({11, 13, 40, 42}) &&
                targets->y == std::vector<double>({20, 22, 10, 12}),
            "The first video frame did not contribute its translated bounds");
    targets = collect_snap_layer_targets({video, 1, none, 128, 8});
    require(targets && targets->x == std::vector<double>({1, 3, 13, 15, 31, 33, 41, 42}) &&
                targets->y == std::vector<double>({0, 2, 21, 23, 0, 2, 11, 12}),
            "The sampled video frame did not use its occupied pixels");
    targets = collect_snap_layer_targets({video, 2, none, 128, 8});
    require(targets && targets->x == std::vector<double>({3, 4, 15, 17, 31, 33}),
            "A video past its transparent source end contributed a target");
    require(!collect_snap_layer_targets({video, 1, none, 25, 8}),
            "Video sampling exceeded the caller's pixel budget");
    std::cout << "CANVAS_SNAP_ANIMATED_TARGETS_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

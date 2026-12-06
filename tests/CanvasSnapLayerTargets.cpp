#include <Canvas/SnapLayerTargets.h>
#include <iiSharedCanvas>

#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// The fixture is caller-owned: each request may inspect it but cannot change
// content, selection, relationships, storage or document history.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Document fixture() {
    Document document;
    document.extent = {96, 96};
    document.timeline.frameCount = 2;
    auto pixels = makeRasterLayer(4, 2, 0);
    for (int y = 0; y != 2; ++y)
        for (int x = 1; x != 3; ++x)
            pixels.pixels[std::size_t(y) * 4 + x] = 0xff334455;
    document.assets.emplace_back(RasterAsset{"pixels", std::move(pixels)});
    for (const auto* id : {"moving", "locked", "hidden", "hidden-child", "other-frame"})
        document.layers.emplace_back(StaticBitmapLayer{{id, id}, StaticSource{"pixels"}});
    for (std::size_t index = 0; index < document.layers.size(); ++index) {
        auto& properties = layerProperties(document.layers[index]);
        properties.transform.translationX = 10 + index * 20;
        properties.transform.translationY = 20;
    }
    layerProperties(document.layers[2]).visible = false;
    layerProperties(document.layers[4]).frameRange = LayerFrameRange{1, 1};
    require(document.relations.groups.insert({"hidden-group", "Hidden", "", LayerGroupMode::PassThrough, false}) &&
                document.relations.groups.assign("hidden-child", "hidden-group") &&
                document.relations.locks.setLayer("locked", LayerLock::Transform),
            "cannot prepare group and lock fixture");
    return document;
}
} // namespace

int main() try {
    auto document = fixture();
    const std::vector<std::string> moving{"moving"};
    const auto before = layerProperties(document.layers[1]).transform;
    auto targets = collect_snap_layer_targets({document, 0, moving, 1024, 16});
    require(targets && targets->x == std::vector<double>({31, 33}) &&
                targets->y == std::vector<double>({20, 22}),
            "visible locked content, alpha bounds, or exclusions are incorrect");
    require(layerProperties(document.layers[1]).transform.translationX == before.translationX &&
                layerProperties(document.layers[1]).transform.translationY == before.translationY,
            "collecting a target changed the source document");

    const std::vector<std::string> linked{"moving", "locked"};
    targets = collect_snap_layer_targets({document, 0, linked, 1024, 16});
    require(targets && targets->x.empty() && targets->y.empty(),
            "a moving linked layer attracted its own movement");
    targets = collect_snap_layer_targets({document, 1, linked, 1024, 16});
    require(targets && targets->x == std::vector<double>({91, 93}),
            "the explicit frame did not select its visible content");
    require(!collect_snap_layer_targets({document, 2, moving, 1024, 16}),
            "an invalid frame was accepted");
    require(!collect_snap_layer_targets({document, 0, moving, 7, 16}),
            "the caller's pixel budget was ignored");
    require(!collect_snap_layer_targets({document, 0, moving, 1024, 4}),
            "the caller's layer count budget was ignored");

    auto transformed = fixture();
    auto& affine = layerProperties(transformed.layers[1]).transform;
    affine.m11 = -2; affine.m22 = 3;
    targets = collect_snap_layer_targets({transformed, 0, moving, 1024, 16});
    require(targets && targets->x == std::vector<double>({24, 28}) &&
                targets->y == std::vector<double>({20, 26}),
            "reflected and scaled alpha bounds were not transformed exactly");
    affine.m11 = 0; affine.m12 = 1; affine.m21 = -1; affine.m22 = 0;
    targets = collect_snap_layer_targets({transformed, 0, moving, 1024, 16});
    require(targets && targets->x == std::vector<double>({28, 30}) &&
                targets->y == std::vector<double>({21, 23}),
            "rotated alpha bounds were not transformed exactly");

    layerProperties(document.layers[1]).appearance.blendIf = BlendIf{};
    require(!collect_snap_layer_targets({document, 0, moving, 1024, 16}),
            "an unmeasurable visible appearance was silently approximated");
    layerProperties(document.layers[1]).visible = false;
    targets = collect_snap_layer_targets({document, 0, moving, 1024, 16});
    require(targets && targets->x.empty(),
            "hidden unmeasurable content prevented other targets from working");
    auto boarded = fixture();
    boarded.artboards.push_back({"board", "Board", {{0, 0}, {96, 96}}, 0xffffffffU, false});
    layerProperties(boarded.layers[1]).artboardId = "board";
    targets = collect_snap_layer_targets({boarded, 0, moving, 1024, 16});
    require(targets && targets->x.empty(), "A hidden artboard's content became a snap target");
    boarded.artboards[0].visible = true;
    require(!collect_snap_layer_targets({boarded, 0, moving, 1024, 16}),
            "An unimplemented visible artboard boundary was silently approximated");
    std::cout << "CANVAS_SNAP_LAYER_TARGETS_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

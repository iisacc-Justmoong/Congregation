#include <Canvas/CustomShapeCapture.h>
#include <iiSharedCanvas>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <variant>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// All geometry is detached test data; the test does not open a window or file.
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document;
    document.extent = {80, 60};
    document.timeline.frameCount = 2;
    VectorPath path;
    path.commands = {MoveTo{{1, 2}}, CubicTo{{3, 4}, {5, 6}, {7, 8}}, LineTo{{9, 10}}, ClosePath{}};
    path.fill = SolidPaint{0xff234567};
    VectorAsset vector{"source-asset", {20, 30}, {std::move(path)}};
    document.assets.emplace_back(std::move(vector));
    document.layers.emplace_back(StaticVectorLayer{{"source-layer", "Source"}, StaticSource{"source-asset"}});
    return document;
}
} // namespace
int main() {
    auto document = fixture();
    auto captured = capture_custom_shape({document, "source-layer", 0, 8, 64});
    require(bool(captured), "A valid closed vector was not captured");
    require(captured->asset.viewport.width == 20 && captured->asset.viewport.height == 30 &&
            captured->asset.paths.size() == 1 && captured->asset.paths[0].commands.size() == 4,
            "Capture lost the source path or extent");
    const auto curve = std::get<CubicTo>(captured->asset.paths[0].commands[1]);
    require(curve.control1.x == 3 && curve.control2.y == 6 && curve.end.x == 7,
            "Capture rasterized or changed cubic controls");
    std::get<MoveTo>(std::get<VectorAsset>(document.assets[0]).paths[0].commands[0]).point.x = 44;
    require(std::get<MoveTo>(captured->asset.paths[0].commands[0]).point.x == 1,
            "The captured shape aliases its source document");
    auto placed = fixture();
    auto& layer = std::get<StaticVectorLayer>(placed.layers[0]);
    layer.properties.transform.translationX = 2;
    layer.properties.artboardId = "board";
    MotionKeyframe key;
    key.frame = 0;
    key.value.position = {3, 4};
    layer.properties.motion.push_back(key);
    Artboard board;
    board.id = "board";
    board.region = {{10, 5}, {20, 30}};
    placed.artboards.push_back(board);
    const auto sampled = capture_custom_shape({placed, "source-layer", 0, 8, 64});
    require(sampled && sampled->transform.translationX == 15 && sampled->transform.translationY == 9,
            "Capture did not sample layer motion and artboard placement");
    auto compound = fixture();
    auto& geometry = std::get<VectorAsset>(compound.assets[0]);
    geometry.paths.push_back(geometry.paths.front());
    ShapeExpression expression;
    expression.nodes = {{ShapeExpressionKind::Path, 0}, {ShapeExpressionKind::Path, 1},
                        {ShapeExpressionKind::Union, 0, 1}};
    expression.root = 2;
    geometry.shape = expression;
    const auto combined = capture_custom_shape({compound, "source-layer", 0, 8, 64});
    require(combined && combined->asset.shape && combined->asset.shape->nodes.size() == 3 &&
            combined->asset.shape->nodes[2].kind == ShapeExpressionKind::Union,
            "Capture lost a compound vector expression");
    geometry.shape->nodes[1].first = 99;
    require(!capture_custom_shape({compound, "source-layer", 0, 8, 64}),
            "A compound shape with an invalid path reference was accepted");
    require(!capture_custom_shape({document, "missing", 0, 8, 64}) &&
            !capture_custom_shape({document, "source-layer", 2, 8, 64}) &&
            !capture_custom_shape({document, "source-layer", 0, 0, 64}) &&
            !capture_custom_shape({document, "source-layer", 0, 8, 3}),
            "An unavailable layer, frame, or resource budget was accepted");
    auto open = fixture();
    std::get<VectorAsset>(open.assets[0]).paths[0].commands.pop_back();
    require(!capture_custom_shape({open, "source-layer", 0, 8, 64}), "An open path was accepted");
    auto malformed = fixture();
    std::get<CubicTo>(std::get<VectorAsset>(malformed.assets[0]).paths[0].commands[1]).end.x =
        std::numeric_limits<double>::quiet_NaN();
    require(!capture_custom_shape({malformed, "source-layer", 0, 8, 64}), "A nonfinite control was accepted");
    auto bitmap = fixture();
    bitmap.assets.emplace_back(RasterAsset{"bitmap", makeRasterLayer(1, 1, 0xff000000)});
    bitmap.layers.emplace_back(StaticBitmapLayer{{"bitmap-layer", "Bitmap"}, StaticSource{"bitmap"}});
    require(!capture_custom_shape({bitmap, "bitmap-layer", 0, 8, 64}), "A raster layer was treated as a vector path");
    auto animated = fixture();
    const auto properties = std::get<StaticVectorLayer>(animated.layers[0]).properties;
    animated.layers[0] = DynamicVectorLayer{properties, DynamicVectorContent{KeyframedSource{{0}}}};
    animated.frames.push_back(Frame{0, {{"source-layer", "source-asset"}}});
    require(bool(capture_custom_shape({animated, "source-layer", 1, 8, 64})),
            "A held animated vector could not be captured");
    std::get<DynamicVectorLayer>(animated.layers[0]).content.frameIndices = {1, 0};
    require(!capture_custom_shape({animated, "source-layer", 1, 8, 64}),
            "An unordered animated source was accepted");
}

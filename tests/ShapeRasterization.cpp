#include <Canvas/ShapeRasterization.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// The complete document and every asset are owned by the test; two layers
// intentionally share geometry so preparation cannot mutate shared content.
Document fixture() {
    Document document; document.extent = {16, 16};
    VectorPath path;
    path.commands = {MoveTo{{1, 1}}, iiSharedCanvas::LineTo{{3, 1}}, iiSharedCanvas::LineTo{{3, 3}},
                     iiSharedCanvas::LineTo{{1, 3}}, ClosePath{}};
    path.fill = SolidPaint{0xff3060a0};
    document.assets.emplace_back(VectorAsset{"vector", {4, 4}, {std::move(path)}});
    document.layers.emplace_back(StaticVectorLayer{{"first", "First"}, StaticSource{"vector"}});
    document.layers.emplace_back(StaticVectorLayer{{"second", "Second"}, StaticSource{"vector"}});
    return document;
}
} // namespace

int main() try {
    auto document = fixture();
    const std::vector<std::string> both{"first", "second"};
    auto result = prepare_shape_rasterization({document, both, 128, 100000});
    require(result && result->size() == 2, "Two selected shapes were not prepared atomically");
    require((*result)[0].layer_id == "first" && (*result)[1].layer_id == "second" &&
            (*result)[0].pixels.width == 4 && (*result)[0].pixels.height == 4 &&
            (*result)[0].pixels.pixels[5] == 0xff3060a0 && (*result)[0].pixels.pixels[0] == 0,
            "Shape rasterization lost the source geometry, color or alpha");
    require(document.assets.size() == 1 && document.layers.size() == 2 &&
            std::holds_alternative<StaticVectorLayer>(document.layers[0]) &&
            std::holds_alternative<StaticVectorLayer>(document.layers[1]),
            "Preparing raster pixels changed shared document content");

    auto& scaled = layerProperties(document.layers[0]).transform;
    scaled.m11 = 2; scaled.m22 = 2;
    const std::vector<std::string> first{"first"};
    auto dense = prepare_shape_rasterization({document, first, 128, 100000});
    require(dense && (*dense)[0].pixels.width == 8 && (*dense)[0].pixels.height == 8 &&
            (*dense)[0].density_x == 2 && (*dense)[0].density_y == 2,
            "Scaled vectors were not sampled at document pixel density");
    require(!prepare_shape_rasterization({document, first, 63, 100000}) &&
            !prepare_shape_rasterization({document, both, 128, 1}),
            "A request exceeded its explicit pixel or work budget");

    auto compound = fixture();
    auto& compound_asset = std::get<VectorAsset>(compound.assets[0]);
    ShapeExpression expression;
    expression.nodes = {{ShapeExpressionKind::Path, 0}, {ShapeExpressionKind::Transform, 0}};
    expression.nodes[1].transform.translationX = 1;
    expression.root = 1; expression.color = 0xff902050;
    compound_asset.shape = expression;
    auto shape = prepare_shape_rasterization({compound, first, 128, 100000});
    require(shape && (*shape)[0].pixels.pixels[1 * 4 + 2] == 0xff902050 &&
            (*shape)[0].pixels.pixels[1 * 4 + 1] == 0,
            "Compound geometry or its transform was not rasterized");
    compound_asset.shape->nodes[1].transform.translationX = 2;
    require(!prepare_shape_rasterization({compound, first, 128, 100000}),
            "A transformed compound extending past its viewport was cropped");

    auto invalid_transform = fixture();
    layerProperties(invalid_transform.layers[0]).transform.translationX = std::numeric_limits<double>::quiet_NaN();
    require(!prepare_shape_rasterization({invalid_transform, first, 128, 100000}),
            "A nonfinite document transform was accepted");

    auto invalid_board = fixture();
    layerProperties(invalid_board.layers[0]).artboardId = "missing-board";
    require(!prepare_shape_rasterization({invalid_board, first, 128, 100000}),
            "A missing artboard was silently treated as the document canvas");

    auto excessive_depth = fixture();
    ShapeExpression deep;
    deep.nodes.push_back({ShapeExpressionKind::Path, 0});
    for (std::uint32_t i = 0; i < 513; ++i)
        deep.nodes.push_back({ShapeExpressionKind::Transform, i});
    deep.root = static_cast<std::uint32_t>(deep.nodes.size() - 1);
    std::get<VectorAsset>(excessive_depth.assets[0]).shape = std::move(deep);
    require(!prepare_shape_rasterization({excessive_depth, first, 128, 1000000}),
            "A deeply nested shape exceeded the safe rendering depth");

    auto& source = std::get<VectorAsset>(document.assets[0]);
    std::get<MoveTo>(source.paths[0].commands[0]).point.x = -2;
    require(!prepare_shape_rasterization({document, first, 128, 100000}),
            "Geometry outside the raster domain was silently cropped");
    const std::vector<std::string> duplicate{"first", "first"};
    require(!prepare_shape_rasterization({document, duplicate, 128, 100000}),
            "Duplicate layer identities were accepted");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

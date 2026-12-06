#include <Canvas/LayerSvgExport.h>
#include <iiSharedCanvas>

#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() try {
    Document vector; vector.extent = {4, 3};
    VectorPath path;
    path.commands = {iiSharedCanvas::MoveTo{{0, 0}}, iiSharedCanvas::LineTo{{3, 0}},
                     iiSharedCanvas::LineTo{{3, 2}}, iiSharedCanvas::ClosePath{}};
    path.fill = SolidPaint{0xff00ff00U};
    vector.assets.emplace_back(VectorAsset{"vector", {4, 3}, {path}});
    vector.layers.emplace_back(StaticVectorLayer{{"shape", "Shape"}, StaticSource{"vector"}});
    check(validate(vector).ok(), "invalid SVG vector fixture");
    const auto before = encodeIisc(vector);
    const auto result = layer_svg_export(vector, "shape", 0, {{0, 0}, {4, 3}});
    check(result && !result->rasterized && result->svg.find("<path") != std::string::npos &&
          result->svg.find("data:image/png") == std::string::npos,
          "SVG did not preserve the vector path");
    check(!layer_svg_export(vector, "missing", 0, {{0, 0}, {4, 3}}) &&
          !layer_svg_export(vector, "shape", 1, {{0, 0}, {4, 3}}) &&
          !layer_svg_export(vector, "shape", 0, {{0, 0}, {0, 3}}) &&
          !layer_svg_export(vector, "shape", 0, {{0, 0}, {5000, 5000}}),
          "SVG accepted an invalid layer, frame, region or work budget");
    const auto after = encodeIisc(vector);
    check(before.ok() && after.ok() && before.bytes == after.bytes, "SVG export changed the document");

    Document raster; raster.extent = {2, 2};
    raster.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(2, 2, 0xff112233U)});
    raster.layers.emplace_back(StaticBitmapLayer{{"raster", "Raster"}, StaticSource{"pixels"}});
    const auto bitmap = layer_svg_export(raster, "raster", 0, {{0, 0}, {2, 2}});
    check(bitmap && bitmap->rasterized && bitmap->svg.find("data:image/png;base64,") != std::string::npos &&
          !bitmap->rasterizedLayers.empty(), "SVG omitted the embedded raster or its loss report");
    LayerProperties clipped{"clipped", "Clipped"}; clipped.appearance.clippedToBelow = true;
    raster.layers.emplace_back(StaticBitmapLayer{clipped, StaticSource{"pixels"}});
    check(!layer_svg_export(raster, "clipped", 0, {{0, 0}, {2, 2}}),
          "SVG silently omitted the clipped layer's unselected base");
    std::cout << "LAYER_SVG_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

#include <Canvas/LayerCssExport.h>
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
    Document document; document.extent = {40, 20}; document.timeline.frameCount = 2;
    FillLayerContent fill; fill.id = "fill"; fill.extent = {7, 4}; fill.color = 0x80ff0000U;
    document.assets.emplace_back(fill);
    LayerProperties properties{"shape", "Shape"};
    properties.transform.translationX = 3;
    MotionValue first, second; second.position.x = 5; second.opacity = 0.5;
    properties.motion = {{0, first}, {1, second}};
    document.layers.emplace_back(StaticBitmapLayer{properties, StaticSource{"fill"}});
    check(validate(document).ok(), "invalid CSS fixture");
    const auto before = encodeIisc(document);
    const auto css = layer_css_export(document, "shape", 1);
    check(css && css->declarations.find("width: 7px") != std::string::npos &&
          css->declarations.find("height: 4px") != std::string::npos &&
          css->declarations.find("matrix(1, 0, 0, 1, 8, 0)") != std::string::npos &&
          css->declarations.find("opacity: 0.5") != std::string::npos &&
          css->declarations.find("#ff000080") != std::string::npos && !css->losses.empty(),
          "CSS did not use the requested frame or report motion loss");
    check(!layer_css_export(document, "missing", 0) && !layer_css_export(document, "shape", 2),
          "CSS accepted an invalid layer or frame");
    const auto after = encodeIisc(document);
    check(before.ok() && after.ok() && before.bytes == after.bytes, "CSS export changed the document");

    Document raster; raster.extent = {2, 2};
    raster.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(2, 2, 0xff112233U)});
    raster.layers.emplace_back(StaticBitmapLayer{{"raster", "Raster"}, StaticSource{"pixels"}});
    const auto missing_content = layer_css_export(raster, "raster", 0);
    check(missing_content && !missing_content->losses.empty(), "CSS omitted raster loss information");
    std::cout << "LAYER_CSS_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

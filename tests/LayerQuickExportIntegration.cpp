#include <Canvas/LayerQuickExport.h>
#include <iiSharedCanvas>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() try {
    Document doc; doc.extent = {8, 6};
    auto red = makeRasterLayer(8, 6, 0);
    auto blue = makeRasterLayer(8, 6, 0);
    for (int y = 1; y < 5; ++y) for (int x = 2; x < 6; ++x)
        red.pixels[y * 8 + x] = 0xffff0000U;
    for (int y = 2; y < 4; ++y) for (int x = 3; x < 5; ++x)
        blue.pixels[y * 8 + x] = 0xff0000ffU;
    doc.assets.emplace_back(RasterAsset{"red-asset", red});
    doc.assets.emplace_back(RasterAsset{"blue-asset", blue});
    doc.layers.emplace_back(StaticBitmapLayer{{"red", "Red"}, StaticSource{"red-asset"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"blue", "Blue"}, StaticSource{"blue-asset"}});
    check(validate(doc).ok(), "invalid quick export fixture");
    const std::array selection{std::string("blue"), std::string("red")};
    const auto resolved = quick_export_targets(doc, selection);
    check(resolved && resolved->size() == 2 && (*resolved)[0].label == "Blue" &&
          (*resolved)[1].label == "Red" && (*resolved)[0].layer_ids == std::vector<std::string>{"blue"},
          "quick export did not resolve selected layers in caller order");
    check(!quick_export_targets(doc, std::array{std::string("blue"), std::string("blue")}) &&
          !quick_export_targets(doc, std::array{std::string("missing")}) &&
          !quick_export_targets(doc, std::span<const std::string>{}),
          "quick export accepted duplicate, missing or empty selections");
    doc.relations.groups.insert({"group", "My group", "", LayerGroupMode::PassThrough, true});
    doc.relations.groups.assign("red", "group"); doc.relations.groups.assign("blue", "group");
    const auto group = quick_export_targets(doc, selection, "group");
    check(group && group->size() == 1 && group->front().label == "My group" &&
          group->front().layer_ids == std::vector<std::string>({"red", "blue"}),
          "quick export did not combine group descendants in document order");
    check(!quick_export_targets(doc, selection, "missing"), "quick export accepted an unknown group");
    const auto before = encodeIisc(doc);
    const std::array targets{QuickExportTarget{"Same", {"red"}},
                             QuickExportTarget{"Same", {"red", "blue"}}};
    const auto result = quick_export_jpg(doc, 0, targets, {});
    check(result && result->size() == 2, "quick export did not return both requested assets");
    check((*result)[0].label == "Same" && (*result)[1].label == "Same" &&
          (*result)[0].bounds.origin.x == 2 && (*result)[0].bounds.origin.y == 1 &&
          (*result)[0].bounds.extent.width == 4 && (*result)[0].bounds.extent.height == 4 &&
          (*result)[1].bounds.extent.width == 4 && (*result)[1].bounds.extent.height == 4,
          "quick export lost request order or content bounds");
    for (const auto& image : *result) {
        auto decoded = decodeBitmap(image.bytes);
        check(decoded.ok() && decoded.asset.pixels.width == 4 && decoded.asset.pixels.height == 4,
              "quick export did not produce a decodable cropped JPEG");
        check(!image.warnings.empty(), "JPEG conversion did not report its losses");
    }
    check((*result)[0].bytes != (*result)[1].bytes, "layer and group exports have identical content");
    doc.pixelAspectRatio = {2, 1};
    const auto wide = quick_export_jpg(doc, 0, std::span(targets).first(1), {});
    check(bool(wide), "quick export rejected a valid pixel aspect ratio");
    const auto decoded_wide = decodeBitmap(wide->front().bytes);
    check(decoded_wide.ok() && decoded_wide.asset.pixels.width == 8 && decoded_wide.asset.pixels.height == 4,
          "quick export did not convert the pixel aspect ratio to square pixels");
    doc.pixelAspectRatio = {1, 1};
    check(!quick_export_jpg(doc, 1, targets, {}) &&
          !quick_export_jpg(doc, 0, std::array{QuickExportTarget{"Missing", {"missing"}}}, {}) &&
          !quick_export_jpg(doc, 0, targets, QuickExportSettings{.maximum_pixels = 3}),
          "quick export accepted an invalid frame, missing layer or exhausted budget");
    auto transparent = makeRasterLayer(8, 6, 0);
    doc.assets.emplace_back(RasterAsset{"empty-asset", std::move(transparent)});
    doc.layers.emplace_back(StaticBitmapLayer{{"empty", "Empty"}, StaticSource{"empty-asset"}});
    check(!quick_export_jpg(doc, 0, std::array{QuickExportTarget{"Empty", {"empty"}}}, {}),
          "quick export accepted a fully transparent result");
    doc.layers.pop_back(); doc.assets.pop_back();
    LayerProperties clipped{"clipped", "Clipped"}; clipped.appearance.clippedToBelow = true;
    doc.layers.emplace_back(StaticBitmapLayer{clipped, StaticSource{"blue-asset"}});
    doc.relations.groups.assign("clipped", "group");
    check(!quick_export_jpg(doc, 0, std::array{QuickExportTarget{"Clipped", {"clipped"}}}, {}),
          "quick export silently removed the clipping base");
    check(bool(quick_export_jpg(doc, 0, std::array{QuickExportTarget{"Clipped group", {"blue", "clipped"}}}, {})),
          "quick export rejected a clipping group with its base");
    doc.relations.groups.assign("clipped", ""); doc.layers.pop_back();
    const auto after = encodeIisc(doc);
    check(before.ok() && after.ok() && before.bytes == after.bytes, "quick export changed the document");

    Document ring; ring.extent = {32, 32};
    auto translucent = makeRasterLayer(32, 32, 0);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x)
        if (x < 4 || y < 4 || x >= 28 || y >= 28) translucent.pixels[y * 32 + x] = 0x80ff0000U;
    ring.assets.emplace_back(RasterAsset{"ring-asset", std::move(translucent)});
    ring.layers.emplace_back(StaticBitmapLayer{{"ring", "Ring"}, StaticSource{"ring-asset"}});
    const auto matte = quick_export_jpg(ring, 0, std::array{QuickExportTarget{"Ring", {"ring"}}}, {.quality = 100});
    check(bool(matte), "transparent export failed");
    const auto matte_image = decodeBitmap(matte->front().bytes);
    check(matte_image.ok(), "transparent export was not a JPEG");
    const auto white = matte_image.asset.pixels.pixels[16 * 32 + 16];
    check((white >> 24) == 255 && ((white >> 16) & 255) > 240 &&
          ((white >> 8) & 255) > 240 && (white & 255) > 240,
          "transparent content was not composited on the opaque white matte");

    Document tiled; tiled.extent = {1030, 8};
    auto strip = makeRasterLayer(1030, 8, 0);
    for (int y = 1; y < 7; ++y) for (int x = 3; x < 1029; ++x)
        strip.pixels[y * 1030 + x] = 0xff00aa55U;
    tiled.assets.emplace_back(RasterAsset{"strip-asset", std::move(strip)});
    tiled.layers.emplace_back(StaticBitmapLayer{{"strip", "Strip"}, StaticSource{"strip-asset"}});
    const auto tiled_output = quick_export_jpg(tiled, 0, std::array{QuickExportTarget{"Strip", {"strip"}}}, {});
    check(bool(tiled_output) && tiled_output->front().bounds.origin.x == 3 &&
          tiled_output->front().bounds.extent.width == 1026 && tiled_output->front().bounds.extent.height == 6,
          "quick export lost content across render tile boundaries");
    const auto tiled_image = decodeBitmap(tiled_output->front().bytes);
    check(tiled_image.ok() && tiled_image.asset.pixels.width == 1026 && tiled_image.asset.pixels.height == 6,
          "quick export encoded incorrect cross-tile dimensions");
    std::cout << "LAYER_QUICK_EXPORT_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

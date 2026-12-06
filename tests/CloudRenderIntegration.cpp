#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiGraphicAdjust>
#include <iiSharedCanvas>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

Document fixture() {
    Document doc; doc.extent = {5, 3}; doc.timeline.frameCount = 2;
    auto image = makeRasterLayer(5, 3, 0);
    image.pixels = {0xff204060U, 0xff607080U, 0xff304030U, 0xffc0a080U, 0xff303030U,
                    0xff805020U, 0x00abcdefU, 0x808090a0U, 0xffa05030U, 0x00abcdefU,
                    0xff404080U, 0xff305070U, 0xffc0b090U, 0xff405060U, 0xff90a0b0U};
    doc.assets.emplace_back(RasterAsset{"asset", std::move(image)});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    return doc;
}
const RasterLayer& pixels(const Artwork& art, FrameIndex frame) {
    const auto* layer = findLayer(art.document(), "paint");
    const auto* asset = layer ? resolveAssetAt(art.document(), *layer, frame) : nullptr;
    const auto* raster = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!raster) throw std::runtime_error("frame bitmap unavailable");
    return raster->pixels;
}
iiGraphicAdjust::Rgba color(std::uint32_t value) {
    return {float((value >> 16) & 255U) / 255, float((value >> 8) & 255U) / 255,
            float(value & 255U) / 255, float(value >> 24) / 255};
}

// Compute the SDK result for the entire original frame, then independently
// blend premultiplied colors through the selection. This catches incorrect
// seeds, tile origins, alpha handling and selection publication.
std::vector<std::uint32_t> reference(const RasterLayer& source, const CloudRenderRequest& request,
                                      const std::vector<std::uint8_t>& coverage, bool locked) {
    auto input = iiGraphicAdjust::fromArgb32(source.width, source.height, source.pixels);
    check(bool(input), "cannot prepare cloud reference");
    const iiGraphicAdjust::CloudsOptions options{color(request.foreground_argb), color(request.background_argb), request.seed};
    auto result = request.kind == CloudRenderKind::clouds
        ? iiGraphicAdjust::clouds(input->view(), options) : iiGraphicAdjust::differenceClouds(input->view(), options);
    check(bool(result), "SDK cloud calculation failed");
    auto converted = iiGraphicAdjust::toArgb32(result->view()); check(bool(converted), "cannot convert cloud reference");
    auto output = source.pixels;
    for (std::size_t i = 0; i < output.size(); ++i) {
        if (!coverage[i]) continue;
        const auto before = source.pixels[i], after = (*converted)[i];
        const double amount = coverage[i] / 255.0, old_alpha = (before >> 24) / 255.0;
        const double new_alpha = locked ? old_alpha : (after >> 24) / 255.0;
        const double alpha = old_alpha * (1.0 - amount) + new_alpha * amount;
        if (std::lround(alpha * 255) == 0) { output[i] = before & 0x00ffffffU; continue; }
        const auto channel = [&](int shift) {
            return std::uint32_t(std::lround((((before >> shift) & 255U) * old_alpha * (1 - amount) +
                                              ((after >> shift) & 255U) * new_alpha * amount) / alpha));
        };
        output[i] = (std::uint32_t(std::lround(alpha * 255)) << 24) |
                    (channel(16) << 16) | (channel(8) << 8) | channel(0);
    }
    return output;
}
void near_pixels(const std::vector<std::uint32_t>& actual, const std::vector<std::uint32_t>& expected) {
    check(actual.size() == expected.size(), "cloud rendering changed frame extent");
    for (std::size_t i = 0; i < actual.size(); ++i) for (int shift : {0, 8, 16, 24})
        check(std::abs(int((actual[i] >> shift) & 255U) - int((expected[i] >> shift) & 255U)) <= 1,
              "cloud result disagrees with the whole-frame SDK and selection reference");
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create cloud test resources");
    const std::vector<std::uint8_t> coverage{0, 255, 128, 0, 255, 255, 255, 128, 0, 255, 0, 255, 255, 128, 0};
    for (const auto kind : {CloudRenderKind::clouds, CloudRenderKind::difference_clouds})
        for (bool locked : {false, true}) {
            auto doc = fixture(); if (locked) doc.relations.locks.setLayer("paint", LayerLock::Transparency);
            Artwork art(directory.path());
            check(art.replace(std::move(doc)) && art.apply_selection_mask(RasterMask{{5, 3}, coverage}),
                  "cannot prepare cloud document and selection");
            const auto original = pixels(art, 0); const auto other = pixels(art, 1).pixels;
            const CloudRenderRequest request{kind, 0xfffa3210U, 0xff1177e0U, 12345};
            const auto expected = reference(original, request, coverage, locked);
            const auto before = art.snapshot(); const auto selection = art.selection_mask_handle();
            check(art.render_clouds(request, 0), "cloud command failed on a valid raster");
            near_pixels(pixels(art, 0).pixels, expected);
            check(pixels(art, 1).pixels == other && art.selection_mask_handle() == selection,
                  "cloud command changed another frame or the selection");
            const auto after = art.snapshot();
            check(after != before && art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after && art.undo(),
                  "cloud command was not one reversible edit");
            check(art.can_redo() && !art.render_clouds(request, 2) && art.snapshot() == before && art.can_redo(),
                  "invalid frame changed the document or redo");
            const CloudRenderRequest invalid{static_cast<CloudRenderKind>(99), request.foreground_argb, request.background_argb, request.seed};
            check(!art.render_clouds(invalid, 0) && art.snapshot() == before && art.can_redo(),
                  "invalid cloud operation changed the document or redo");
        }
    // A wide frame crosses the 512-pixel partition used by other filters.
    // Every output pixel must still match one whole-frame cloud calculation.
    Document wide; wide.extent = {1025, 2};
    wide.assets.emplace_back(RasterAsset{"asset", makeRasterLayer(1025, 2, 0x80608040U)});
    wide.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    Artwork across(directory.path());
    std::vector<std::uint8_t> wide_coverage(2050, 255);
    wide_coverage[511] = 128; wide_coverage[512] = 128; wide_coverage[1024] = 0;
    check(across.replace(std::move(wide)) && across.apply_selection_mask(RasterMask{{1025, 2}, wide_coverage}),
          "cannot prepare a cloud frame across tile boundaries");
    const CloudRenderRequest wide_request{CloudRenderKind::clouds, 0xffe01080U, 0xff3060c0U, 84};
    const auto wide_expected = reference(pixels(across, 0), wide_request, wide_coverage, false);
    check(across.render_clouds(wide_request, 0), "cannot render clouds across tile boundaries");
    near_pixels(pixels(across, 0).pixels, wide_expected);

    Artwork first(directory.path()), same(directory.path()), different(directory.path());
    check(first.replace(fixture()) && same.replace(fixture()) && different.replace(fixture()), "cannot prepare seed fixtures");
    const CloudRenderRequest a{CloudRenderKind::clouds, 0xff1200ffU, 0xffd0fa21U, 12};
    auto b = a; b.seed = 13;
    check(first.render_clouds(a, 0) && same.render_clouds(a, 0) && different.render_clouds(b, 0), "cannot compare cloud seeds");
    check(pixels(first, 0).pixels == pixels(same, 0).pixels && pixels(first, 0).pixels != pixels(different, 0).pixels,
          "cloud seed was ignored or was not deterministic");
    auto doc = fixture(); doc.relations.locks.setLayer("paint", LayerLock::Pixels);
    Artwork locked(directory.path()); check(locked.replace(std::move(doc)), "cannot prepare a locked cloud layer");
    const auto before = locked.snapshot();
    check(!locked.render_clouds(a, 0) && locked.snapshot() == before, "cloud command ignored the pixel lock");
    std::cout << "CLOUD_RENDER_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

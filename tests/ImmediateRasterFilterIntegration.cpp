#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiGraphicAdjust>
#include <iiSharedCanvas>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Compute the expected masked result from the independently invoked SDK.
// Floating-point premultiplied interpolation provides an independent reference
// for partially transparent source and result pixels.
std::vector<std::uint32_t> reference(const RasterLayer& source, ImmediateRasterFilter operation,
                                     const std::vector<std::uint8_t>& coverage, bool lock_transparency) {
    auto image = iiGraphicAdjust::fromArgb32(source.width, source.height, source.pixels);
    check(bool(image), "cannot prepare filter reference");
    const auto filter = [&]() -> iiGraphicAdjust::Result<iiGraphicAdjust::Image> {
        switch (operation) {
        case ImmediateRasterFilter::blur: return iiGraphicAdjust::blur(image->view());
        case ImmediateRasterFilter::blur_more: return iiGraphicAdjust::blurMore(image->view());
        case ImmediateRasterFilter::despeckle: return iiGraphicAdjust::despeckle(image->view());
        case ImmediateRasterFilter::facet: return iiGraphicAdjust::facet(image->view());
        case ImmediateRasterFilter::fragment: return iiGraphicAdjust::fragment(image->view());
        case ImmediateRasterFilter::find_edges: return iiGraphicAdjust::findEdges(image->view());
        case ImmediateRasterFilter::solarize: return iiGraphicAdjust::solarize(image->view());
        case ImmediateRasterFilter::ntsc_colors: return iiGraphicAdjust::ntscColors(image->view());
        }
        throw std::runtime_error("unknown test filter");
    };
    auto filtered = filter(); check(bool(filtered), "SDK filter reference failed");
    auto converted = iiGraphicAdjust::toArgb32(filtered->view()); check(bool(converted), "cannot convert filter reference");
    auto output = source.pixels;
    for (std::size_t i = 0; i < output.size(); ++i) {
        const auto before = source.pixels[i], after = (*converted)[i];
        const double amount = coverage[i] / 255.0;
        const double original_alpha = (before >> 24) / 255.0;
        const double result_alpha = lock_transparency ? original_alpha : (after >> 24) / 255.0;
        const double alpha = original_alpha * (1.0 - amount) + result_alpha * amount;
        if (!coverage[i]) continue;
        if (std::lround(alpha * 255.0) == 0) { output[i] = before & 0x00ffffffU; continue; }
        const auto channel = [&](int shift) {
            const double original = (before >> shift) & 255U, result = (after >> shift) & 255U;
            return std::uint32_t(std::lround((original * original_alpha * (1.0 - amount) +
                                             result * result_alpha * amount) / alpha));
        };
        output[i] = (std::uint32_t(std::lround(alpha * 255.0)) << 24) |
                    (channel(16) << 16) | (channel(8) << 8) | channel(0);
    }
    return output;
}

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
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) throw std::runtime_error("frame bitmap unavailable");
    return bitmap->pixels;
}
void near_pixels(const std::vector<std::uint32_t>& actual, const std::vector<std::uint32_t>& expected) {
    check(actual.size() == expected.size(), "filter changed the raster extent");
    for (std::size_t i = 0; i < actual.size(); ++i)
        for (int shift : {0, 8, 16, 24})
            check(std::abs(int((actual[i] >> shift) & 255U) - int((expected[i] >> shift) & 255U)) <= 1,
                  "filter result disagrees with premultiplied reference");
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot create filter test resources");
    const std::vector<std::uint8_t> coverage{0, 255, 128, 0, 255, 255, 255, 128, 0, 255, 0, 255, 255, 128, 0};
    const std::array filters{ImmediateRasterFilter::blur, ImmediateRasterFilter::blur_more,
        ImmediateRasterFilter::despeckle, ImmediateRasterFilter::facet, ImmediateRasterFilter::fragment,
        ImmediateRasterFilter::find_edges, ImmediateRasterFilter::solarize, ImmediateRasterFilter::ntsc_colors};
    int changed = 0;
    for (const auto operation : filters) for (bool locked : {false, true}) {
        auto doc = fixture(); if (locked) doc.relations.locks.setLayer("paint", LayerLock::Transparency);
        Artwork art(directory.path());
        check(art.replace(std::move(doc)) && art.apply_selection_mask(RasterMask{{5, 3}, coverage}),
              "cannot prepare filtered document");
        const auto original = pixels(art, 0); const auto expected = reference(original, operation, coverage, locked);
        const auto other_frame = pixels(art, 1).pixels; const auto selection = art.selection_mask_handle();
        const auto before = art.snapshot(); const auto revision = art.revision();
        const auto generation = art.history_generation(); const bool could_undo = art.can_undo();
        check(art.apply_immediate_filter(operation, 0), "immediate filter failed");
        near_pixels(pixels(art, 0).pixels, expected);
        check(pixels(art, 1).pixels == other_frame && art.selection_mask_handle() == selection,
              "filter changed another frame or the selection");
        if (pixels(art, 0).pixels != original.pixels) {
            ++changed; const auto after = art.snapshot();
            check(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after && art.undo(),
                  "filter did not produce one reversible history entry");
            check(art.can_redo() && !art.apply_immediate_filter(static_cast<ImmediateRasterFilter>(999), 0) &&
                  !art.apply_immediate_filter(operation, 2) && art.snapshot() == before && art.can_redo(),
                  "invalid filter changed the document or redo");
        } else check(art.revision() == revision && art.history_generation() == generation && art.can_undo() == could_undo,
                     "no-op filter changed the existing history");
    }
    check(changed >= 8, "filter fixture did not exercise enough changed output");

    Artwork blur(directory.path()); check(blur.replace(fixture()), "cannot prepare transparent blur");
    check(blur.apply_immediate_filter(ImmediateRasterFilter::blur, 0) && (pixels(blur, 0).pixels[6] >> 24) > 0,
          "blur did not spread visible pixels into transparent neighbors");
    auto locked = fixture(); locked.relations.locks.setLayer("paint", LayerLock::Pixels);
    Artwork rejected(directory.path()); check(rejected.replace(std::move(locked)), "cannot prepare locked filter");
    const auto before = rejected.snapshot();
    check(!rejected.apply_immediate_filter(ImmediateRasterFilter::blur, 0) && rejected.snapshot() == before,
          "filter ignored a pixel lock");
    std::cout << "IMMEDIATE_RASTER_FILTER_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

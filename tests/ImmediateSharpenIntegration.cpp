#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiGraphicAdjust>
#include <iiSharedCanvas>

#include <array>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// The independent reference always filters the complete unmasked image first.
// This catches the important boundary case where pixels outside a selection
// must influence the neighborhood without themselves being changed.
std::vector<std::uint32_t> reference(const RasterLayer& source, SharpenFilter operation,
                                     const std::vector<std::uint8_t>& coverage) {
    auto image = iiGraphicAdjust::fromArgb32(source.width, source.height, source.pixels);
    check(bool(image), "cannot prepare sharpening reference");
    auto filtered = operation == SharpenFilter::sharpen ? iiGraphicAdjust::filterSharpen(image->view()) :
                    operation == SharpenFilter::more ? iiGraphicAdjust::sharpenMore(image->view()) :
                                                       iiGraphicAdjust::sharpenEdges(image->view());
    check(bool(filtered), "reference sharpening failed");
    auto converted = iiGraphicAdjust::toArgb32(filtered->view());
    check(bool(converted), "cannot convert sharpening reference");
    auto expected = source.pixels;
    auto mix = [](unsigned a, unsigned b, unsigned n) { return (a * (255 - n) + b * n + 127) / 255; };
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto before = source.pixels[i];
        if (!coverage[i] || !(before >> 24)) continue;
        const auto after = (*converted)[i];
        expected[i] = (before & 0xff000000U) |
            (mix((before >> 16) & 255, (after >> 16) & 255, coverage[i]) << 16) |
            (mix((before >> 8) & 255, (after >> 8) & 255, coverage[i]) << 8) |
            mix(before & 255, after & 255, coverage[i]);
    }
    return expected;
}

Document fixture() {
    Document doc; doc.extent = {5, 3}; doc.timeline.frameCount = 2;
    auto image = makeRasterLayer(5, 3, 0);
    image.pixels = {
        0xff204060U, 0xff607080U, 0xff304030U, 0xffc0a080U, 0xff303030U,
        0xff805020U, 0x80706050U, 0xff8090a0U, 0xffa05030U, 0x00abcdefU,
        0xff404080U, 0xff305070U, 0xffc0b090U, 0xff405060U, 0xff90a0b0U};
    doc.assets.emplace_back(RasterAsset{"asset", std::move(image)});
    doc.layers.emplace_back(StaticBitmapLayer{{"paint", "Paint"}, StaticSource{"asset"}});
    return doc;
}
const RasterLayer& pixels(const Artwork& art, FrameIndex frame) {
    const auto* layer = findLayer(art.document(), "paint");
    const auto* asset = layer ? resolveAssetAt(art.document(), *layer, frame) : nullptr;
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) throw std::runtime_error("frame bitmap is unavailable");
    return bitmap->pixels;
}
}

int main() try {
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::temp_directory_path());
    check(directory.isValid(), "cannot create sharpening resources");
    const std::vector<std::uint8_t> coverage = {0, 255, 128, 0, 255, 255, 128, 255, 0, 255, 0, 255, 255, 128, 0};
    std::array<std::vector<std::uint32_t>, 3> outputs;
    std::size_t index = 0;
    for (auto operation : {SharpenFilter::sharpen, SharpenFilter::more, SharpenFilter::edges}) {
        Artwork art(directory.path());
        check(art.replace(fixture()) && art.apply_selection_mask(RasterMask{{5, 3}, coverage}),
              "cannot prepare selected sharpening fixture");
        const auto saved = directory.path() / ("source-" + std::to_string(index) + ".iisc");
        check(art.save(saved), "cannot save sharpening fixture");
        const auto disk = iiFileProvider::native::File::read(saved);
        const auto original = pixels(art, 0);
        const auto expected = reference(original, operation, coverage);
        const auto frame1 = pixels(art, 1).pixels;
        const auto before = art.snapshot();
        const auto selection = art.selection_mask_handle();
        check(expected != original.pixels, "sharpening fixture did not exercise a pixel change");
        check(art.sharpen(operation, 0), "immediate sharpening failed");
        outputs[index++] = pixels(art, 0).pixels;
        check(pixels(art, 0).pixels == expected && pixels(art, 1).pixels == frame1 &&
              art.selection_mask_handle() == selection, "sharpening broke selection, alpha, neighborhood or frame isolation");
        check(iiFileProvider::native::File::read(saved) == disk, "sharpening changed the saved source");
        const auto after = art.snapshot();
        check(art.undo() && art.snapshot() == before && art.selection_mask_handle() == selection &&
              art.redo() && art.snapshot() == after, "sharpening was not one reversible edit");
        check(art.undo() && art.can_redo(), "cannot prepare redo preservation");
        const auto revision = art.revision();
        check(!art.sharpen(static_cast<SharpenFilter>(999), 0) &&
              !art.sharpen(operation, 2) && art.snapshot() == before &&
              art.revision() == revision && art.can_redo(), "invalid sharpening changed document or redo");
    }
    check(outputs[0] != outputs[1] && outputs[1] != outputs[2], "distinct sharpening recipes produced identical results");

    // The selection lives in canvas coordinates, not bitmap coordinates.
    // The final bitmap column is outside the canvas after this translation.
    auto moved_doc = fixture();
    layerProperties(moved_doc.layers.front()).transform.translationX = 1;
    Artwork moved(directory.path());
    check(moved.replace(std::move(moved_doc)) && moved.apply_selection_mask(RasterMask{{5, 3}, coverage}),
          "cannot prepare transformed sharpening fixture");
    auto moved_coverage = coverage;
    for (int y = 0; y < 3; ++y) for (int x = 0; x < 5; ++x)
        moved_coverage[std::size_t(y) * 5 + x] = x < 4 ? coverage[std::size_t(y) * 5 + x + 1] : 0;
    const auto moved_expected = reference(pixels(moved, 0), SharpenFilter::more, moved_coverage);
    check(moved.sharpen(SharpenFilter::more, 0) && pixels(moved, 0).pixels == moved_expected,
          "sharpening did not project the selection through the layer transform");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("paint", LayerLock::Pixels);
    Artwork locked(directory.path()); check(locked.replace(std::move(locked_doc)), "cannot prepare locked fixture");
    const auto before = locked.snapshot(); const auto revision = locked.revision();
    check(!locked.sharpen(SharpenFilter::sharpen, 0) && locked.snapshot() == before &&
          locked.revision() == revision && !locked.can_undo(), "sharpening ignored the pixel lock");

    auto hidden_doc = fixture(); layerProperties(hidden_doc.layers.front()).visible = false;
    Artwork hidden(directory.path()); check(hidden.replace(std::move(hidden_doc)), "cannot prepare hidden fixture");
    const auto hidden_before = hidden.snapshot();
    check(!hidden.sharpen(SharpenFilter::edges, 0) && hidden.snapshot() == hidden_before && !hidden.can_undo(),
          "sharpening changed a hidden layer");

    auto multiple_doc = fixture();
    multiple_doc.layers.emplace_back(StaticBitmapLayer{{"second", "Second"}, StaticSource{"asset"}});
    Artwork multiple(directory.path());
    check(multiple.replace(std::move(multiple_doc)) && multiple.select_layers({"paint", "second"}, "paint"),
          "cannot prepare multiple-layer fixture");
    const auto multiple_before = multiple.snapshot();
    check(!multiple.sharpen(SharpenFilter::sharpen, 0) && multiple.snapshot() == multiple_before && !multiple.can_undo(),
          "sharpening silently changed only one of multiple selected layers");

    auto uniform = fixture();
    std::get<RasterAsset>(uniform.assets[0]).pixels = makeRasterLayer(5, 3, 0xff808080U);
    Artwork noop(directory.path()); check(noop.replace(std::move(uniform)), "cannot prepare no-op fixture");
    const auto noop_before = noop.snapshot(); const auto noop_revision = noop.revision();
    check(noop.sharpen(SharpenFilter::sharpen, 0) && noop.snapshot() == noop_before &&
          noop.revision() == noop_revision && !noop.can_undo(), "unchanged sharpening created history");
    std::cout << "IMMEDIATE_SHARPEN_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// Three different RGB distributions exercise the channel-specific and
// common-range algorithms. A transparent pixel retains its hidden RGB.
Document fixture() {
    Document doc; doc.extent = {4, 1}; doc.timeline.frameCount = 2;
    auto image = makeRasterLayer(4, 1, 0);
    image.pixels = {0xff203040U, 0x80808080U, 0xffc0d0e0U, 0x00abcdefU};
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
    check(directory.isValid(), "cannot create automatic adjustment resources");
    Artwork tone(directory.path());
    RasterMask selection{{4, 1}, {255, 128, 255, 0}};
    check(tone.replace(fixture()) && tone.apply_selection_mask(std::move(selection)), "cannot prepare tone fixture");
    const auto saved = directory.path() / "tone-source.iisc";
    check(tone.save(saved), "cannot save tone fixture");
    const auto source = iiFileProvider::native::File::read(saved);
    const auto before = tone.snapshot(); const auto selected = tone.selection_mask_handle();
    const auto frame1 = pixels(tone, 1).pixels;
    check(tone.auto_adjust(AutoAdjustment::tone, 0), "auto tone failed");
    const auto adjusted = pixels(tone, 0).pixels;
    check(adjusted[0] == 0xff000000U && adjusted[2] == 0xffffffffU && adjusted[3] == 0x00abcdefU &&
          adjusted[1] == 0x808d8073U && pixels(tone, 1).pixels == frame1 &&
          tone.selection_mask_handle() == selected, "auto tone lost selection, alpha or another frame");
    check(iiFileProvider::native::File::read(saved) == source, "auto tone changed the saved source");
    const auto after = tone.snapshot();
    check(tone.undo() && tone.snapshot() == before && tone.selection_mask_handle() == selected &&
          tone.redo() && tone.snapshot() == after, "auto tone was not one reversible edit");

    Artwork contrast(directory.path());
    check(contrast.replace(fixture()) && contrast.auto_adjust(AutoAdjustment::contrast, 0), "auto contrast failed");
    const auto common = pixels(contrast, 0).pixels;
    check((common[0] & 0xffU) > 0 && ((common[0] >> 16) & 0xffU) == 0 &&
          (common[2] & 0xffU) == 255 && ((common[2] >> 16) & 0xffU) < 255 &&
          (common[1] >> 24) == 128, "auto contrast did not preserve a common color range");

    Artwork color(directory.path());
    check(color.replace(fixture()) && color.auto_adjust(AutoAdjustment::color, 0), "auto color failed");
    const auto neutral = pixels(color, 0).pixels[1];
    const auto red = (neutral >> 16) & 255U, green = (neutral >> 8) & 255U, blue = neutral & 255U;
    check((neutral >> 24) == 128 && red >= 126 && red <= 129 && green >= 126 && green <= 129 &&
          blue >= 126 && blue <= 129, "auto color did not neutralize the channel medians");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("paint", LayerLock::Pixels);
    Artwork locked(directory.path()); check(locked.replace(std::move(locked_doc)), "cannot create locked fixture");
    const auto locked_before = locked.snapshot(); const auto locked_revision = locked.revision();
    check(!locked.auto_adjust(AutoAdjustment::tone, 0) && locked.snapshot() == locked_before &&
          locked.revision() == locked_revision && !locked.can_undo(), "automatic adjustment ignored a pixel lock");

    Artwork noop(directory.path());
    auto constant = fixture();
    std::get<RasterAsset>(constant.assets[0]).pixels = makeRasterLayer(4, 1, 0xff808080U);
    check(noop.replace(std::move(constant)), "cannot create no-op fixture");
    const auto noop_before = noop.snapshot(); const auto noop_revision = noop.revision();
    check(noop.auto_adjust(AutoAdjustment::tone, 0) && noop.snapshot() == noop_before &&
          noop.revision() == noop_revision && !noop.can_undo(), "no-op automatic adjustment changed history");
    check(!noop.auto_adjust(AutoAdjustment::tone, 2) && noop.snapshot() == noop_before,
          "automatic adjustment accepted an invalid frame");
    std::cout << "IMAGE_AUTO_ADJUST_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

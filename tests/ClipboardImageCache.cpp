#include <Application/ClipboardImageCache.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
ClipboardImageFingerprint fingerprint(char value) {
    return {"image/png", std::string(64, value), 23};
}
}

int main() try {
    ClipboardImageCache cache;
    auto pixels = makeRasterLayer(2, 2, 0xff2080c0U);
    auto retained = prepare_clipboard_image(std::move(pixels), fingerprint('a'), 64);
    require(retained.has_value(), "A bounded copied image could not be retained");
    cache.image = std::move(*retained);
    const auto* matched = resolve_cached_clipboard_image(cache, fingerprint('a'));
    require(matched && matched->width == 2 && matched->height == 2 && matched->pixels.size() == 4 &&
            matched->pixels[0] == 0xff2080c0U, "Matching clipboard data did not reuse the owned pixels");
    require(!resolve_cached_clipboard_image(cache, fingerprint('b')) && !cache.image,
            "An external clipboard replacement reused stale pixels");
    auto second = prepare_clipboard_image(makeRasterLayer(2, 2, 0xffa04020U), fingerprint('c'), 64);
    require(second.has_value(), "The clipboard could not retain a second owned image");
    cache.image = std::move(*second);
    require(!resolve_cached_clipboard_image(cache, std::nullopt) && !cache.image,
            "A text-only or unavailable image left stale pixels retained");
    auto third = prepare_clipboard_image(makeRasterLayer(2, 2, 0xff102030U), fingerprint('d'), 64);
    require(third.has_value(), "Cannot prepare a purge fixture");
    cache.image = std::move(*third);
    require(purge_clipboard_image(cache) >= 4 * sizeof(std::uint32_t) && !cache.image &&
            purge_clipboard_image(cache) == 0, "Purge did not release the owned pixel storage idempotently");
    require(!prepare_clipboard_image(makeRasterLayer(2, 2, 0), fingerprint('e'), 15),
            "A copied image exceeded the explicit memory limit");
    auto malformed = makeRasterLayer(2, 2, 0); malformed.pixels.pop_back();
    require(!prepare_clipboard_image(std::move(malformed), fingerprint('f'), 64) &&
            !prepare_clipboard_image(makeRasterLayer(2, 2, 0), {"", std::string(64, 'a'), 23}, 64) &&
            !prepare_clipboard_image(makeRasterLayer(2, 2, 0), {"image/png", "bad", 23}, 64),
            "Malformed pixels or clipboard identity were retained");
    std::cout << "PURGE_CLIPBOARD_POLICY_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

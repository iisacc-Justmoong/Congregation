#include <Application/ClipboardImageCache.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
ClipboardImageFingerprint identity(const std::vector<std::uint8_t>& bytes) {
    const std::string_view view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return {"image/png", iiFileProvider::native::sha256(view), bytes.size()};
}
}

int main() try {
    // Fake native bytes are owned entirely by the test. Real codecs and the
    // production cache policy run without reading or writing a system clipboard.
    auto source = makeRasterLayer(2, 2, 0);
    source.pixels = {0xff123456U, 0x8070a0d0U, 0x00010203U, 0x01f02040U};
    const auto encoded = encodeBitmap(source); require(encoded.ok(), "Cannot encode the clipboard fixture");
    auto decoded = decodeBitmap(encoded.bytes); require(decoded.ok(), "Cannot decode the clipboard fixture");
    ClipboardImageCache cache;
    auto retained = prepare_clipboard_image(source, identity(encoded.bytes), 4096);
    require(retained.has_value(), "The clipboard fixture exceeded its explicit limit");
    cache.image = std::move(*retained);
    const auto* internal = resolve_cached_clipboard_image(cache, identity(encoded.bytes));
    require(internal && internal->pixels == decoded.asset.pixels.pixels,
            "An internal paste differs from decoding the exported clipboard image");
    auto system_bytes = encoded.bytes;
    require(purge_clipboard_image(cache) >= source.pixels.size() * sizeof(std::uint32_t) &&
            system_bytes == encoded.bytes, "Purge changed the fake native clipboard");
    auto fallback = decodeBitmap(system_bytes);
    require(fallback.ok() && fallback.asset.pixels.pixels == decoded.asset.pixels.pixels,
            "A normal paste could not use the unchanged native representation after purge");
    auto replacement = makeRasterLayer(2, 2, 0xffabcdefU);
    auto foreign = encodeBitmap(replacement); require(foreign.ok(), "Cannot encode a foreign clipboard image");
    cache.image = prepare_clipboard_image(source, identity(encoded.bytes), 4096);
    require(cache.image && !resolve_cached_clipboard_image(cache, identity(foreign.bytes)) && !cache.image,
            "A foreign clipboard replacement retained or reused stale pixels");
    std::cout << "PURGE_CLIPBOARD_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

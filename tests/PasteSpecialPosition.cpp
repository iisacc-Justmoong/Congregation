#include <Application/ClipboardImageCache.h>
#include <iiSharedCanvas>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
ClipboardImageFingerprint fingerprint(char value) {
    return {"image/png", std::string(64, value), 32};
}
}

// Placement is pure data: clipboard IO and document ownership stay outside
// the calculation, and overflow cannot publish a partial document edit.
int main() try {
    const auto offset = clipboard_relative_origin({-18, 76}, {-30, 50});
    require(offset == ClipboardImageOffset{12, 26}, "relative source position was not retained");
    const auto destination = clipboard_absolute_origin(offset, {100, -200});
    require(destination && *destination == CanvasOrigin{112, -174}, "destination canvas origin was not applied");
    require(!clipboard_absolute_origin({1, 0}, {std::numeric_limits<std::int32_t>::max(), 0}) &&
            !clipboard_absolute_origin({0, -1}, {0, std::numeric_limits<std::int32_t>::min()}),
            "coordinate overflow was accepted");

    ClipboardImageCache cache;
    auto image = prepare_clipboard_image(makeRasterLayer(2, 2, 0xff80a0c0), fingerprint('a'), 64, offset);
    require(image && image->relative_origin == offset, "source position was not retained with owned pixels");
    cache.image = std::move(*image);
    require(resolve_cached_clipboard_image(cache, fingerprint('a')) && cache.image &&
            cache.image->relative_origin == offset, "matching clipboard bytes lost their placement");
    require(!resolve_cached_clipboard_image(cache, fingerprint('b')) && !cache.image,
            "replaced clipboard bytes retained stale position metadata");
    auto external = prepare_clipboard_image(makeRasterLayer(1, 1, 0xff000000), fingerprint('c'), 64);
    require(external && !external->relative_origin, "an external image acquired invented position metadata");
    return 0;
} catch (const std::exception&) { return 1; }

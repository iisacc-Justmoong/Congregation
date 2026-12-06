#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void inspect(const Document& document, FrameIndex start) {
    const auto& item = document.layers.back();
    const auto* dynamic = std::get_if<DynamicBitmapLayer>(&item);
    const auto* range = dynamic ? &dynamic->properties.frameRange : nullptr;
    const auto duration = defaultDynamicLayerTimelineRange(document.timeline.frameRate);
    check(dynamic && range && *range && duration && **range == LayerFrameRange{start, FrameIndex(start + duration->lastFrame)},
          "The blank video does not start at the requested frame");
    check(dynamic->content.frameIndices == std::vector<FrameIndex>{0}, "The SDK frame-zero owner was not retained");
    const auto* source = resolveAssetAt(document, item, start);
    const auto* raster = source ? std::get_if<RasterAsset>(source) : nullptr;
    check(raster && std::ranges::all_of(raster->pixels.pixels, [](auto pixel) { return pixel == 0; }),
          "The new video content is not transparent");
    if (start) check(resolveAssetAt(document, item, start - 1) == nullptr, "Video exposed before its start");
}
}
// The fixture and its temporary directory are owned by the caller; these
// checks never open an application window or access a system video device.
int main(int argc, char** argv) try {
    if (argc == 4 && std::string_view(argv[1]) == "--fixture") {
        Artwork art(argv[2]); check(art.create(8, 6), "Cannot create fixture");
        auto document = art.document(); document.timeline.frameCount = 40;
        check(art.replace(std::move(document)) && art.save(argv[3]), "Cannot save fixture"); return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--inspect") {
        const auto bytes = iiFileProvider::native::File::read(argv[2]);
        const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        check(decoded.ok(), "Cannot decode saved video"); inspect(decoded.document, 23); return 0;
    }
    check(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]); check(temp.isValid(), "Cannot allocate test directory");
    Artwork art(temp.path()); check(art.create(8, 6), "Cannot create fixture");
    auto document = art.document(); document.timeline.frameCount = 40;
    check(art.replace(std::move(document)), "Cannot extend fixture timeline");
    const auto before = art.snapshot(); const auto selected = art.selected();
    if (!art.add_blank_video_layer(23)) throw std::runtime_error("Cannot create video at playhead: " + art.error());
    inspect(art.document(), 23);
    check(art.document().timeline.frameCount == 143, "The video did not extend the timeline");
    const auto after = art.snapshot();
    // Editing one video frame must not paint the next held frame.
    FloodOptions direct; direct.current_layer = true; direct.target_current = true;
    if (!art.fill_at({1, 1}, 0xff336699U, 23, direct)) throw std::runtime_error("Cannot paint video frame: " + art.error());
    const auto* painted_layer = findLayer(art.document(), art.selected());
    const auto* first = painted_layer ? resolveAssetAt(art.document(), *painted_layer, 23) : nullptr;
    const auto* next = painted_layer ? resolveAssetAt(art.document(), *painted_layer, 24) : nullptr;
    const auto* first_raster = first ? std::get_if<RasterAsset>(first) : nullptr;
    const auto* next_raster = next ? std::get_if<RasterAsset>(next) : nullptr;
    check(first_raster && next_raster && first_raster->pixels.pixels[0] == 0xff336699U &&
          next_raster->pixels.pixels[0] == 0, "Painting leaked into another video frame");
    check(art.undo() && art.snapshot() == after, "Undo did not restore the blank frame");
    check(art.undo() && art.snapshot() == before && art.selected() == selected && art.redo() && art.snapshot() == after,
          "Video creation is not one reversible edit");
    const auto path = temp.path() / "video.iisc";
    check(art.save_copy(path, SaveCopyFormat::native), "Cannot save video");
    const auto bytes = iiFileProvider::native::File::read(path);
    const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    check(decoded.ok(), "Cannot reopen video"); inspect(decoded.document, 23);
    check(art.undo() && art.can_redo(), "Cannot prepare failure history");
    const auto unchanged = art.snapshot(); const auto revision = art.revision();
    check(!art.add_blank_video_layer(40) && art.snapshot() == unchanged && art.revision() == revision && art.can_redo(),
          "An out-of-range playhead changed document or history");
    check(art.redo() && art.snapshot() == after, "A rejected request destroyed redo");
    Artwork overflow(temp.path()); check(overflow.create(2, 2), "Cannot prepare overflow fixture");
    auto huge = overflow.document(); huge.timeline.frameCount = std::numeric_limits<FrameIndex>::max();
    check(overflow.replace(std::move(huge)), "Cannot set up overflow timeline");
    const auto prior = overflow.snapshot();
    check(!overflow.add_blank_video_layer(std::numeric_limits<FrameIndex>::max() - 1) && overflow.snapshot() == prior,
          "A frame range overflow was accepted");
    return 0;
} catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }

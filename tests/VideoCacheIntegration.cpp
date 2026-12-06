#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <iiFileProvider>
#include <iiGUI/WidgetState.h>
#include <iiSDKCore>
#include <iiSharedCanvas>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class T> T take(ii::core::Result<T> value) { if (!value) throw std::runtime_error(value.error().message); return std::move(*value); }
void good(ii::core::Result<void> value) { if (!value) throw std::runtime_error(value.error().message); }
Document video_fixture() {
    Document doc; doc.extent = {4, 2}; doc.timeline.frameCount = 2; doc.timeline.frameRate = {24, 1};
    doc.assets.emplace_back(VideoAsset{"video", {24, 1}, {makeRasterLayer(4, 2, 0xffff0000U), makeRasterLayer(4, 2, 0xff0000ffU)}});
    doc.layers.emplace_back(VideoLayer{{"video-layer", "Video"}, StaticSource{"video"}}); return doc;
}
std::shared_ptr<const ii::gui::RasterImage> tile(const ii::gui::CanvasFrame& frame) {
    const auto match = [](const auto& run) { return run.image && run.image->width() == 4 && run.image->height() == 2; };
    for (const auto& run : frame.images) if (match(run)) return run.image;
    for (const auto& overlay : frame.overlays) for (const auto& run : overlay.images) if (match(run)) return run.image;
    throw std::runtime_error("The composed video tile is unavailable");
}
}
int main(int argc, char** argv) try {
    require(argc == 2, "An isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    require(directory.isValid(), "Cannot create test resources");
    Artwork art(directory.path()); require(art.replace(video_fixture()), "Cannot prepare video document");
    const auto bytes = art.snapshot(); const auto revision = art.revision(); const auto history = art.history_generation();
    auto tree = std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task) { task(); });
    auto host = take(tree->content_host({}, "video-cache-host", {160, 160})); ii::gui::Widget surface;
    good(host.set_content([&](ii::gui::WidgetBuilder& builder) -> ii::core::Result<void> {
        auto item = builder.absolute_stack({}, "video-cache-canvas", {160, 160});
        if (!item) return std::unexpected(item.error()); surface = *item; return {};
    }));
    (void)take(tree->drawing_snapshot({160,160}));
    CanvasView view(art); view.rulers = false; view.attach(surface);
    std::weak_ptr<const ii::gui::RasterImage> old;
    { auto image = tile(take(tree->drawing_snapshot({160,160}))); require(image->rgba()[0] == 255, "First frame is not red"); old = image; }
    view.set_frame(1); require(!old.expired(), "The first frame was not retained as a cache entry");
    auto current = tile(take(tree->drawing_snapshot({160,160})));
    require(current->rgba()[2] == 255, "Second frame is not blue");
    const auto before_uploads = view.viewport().uploads;
    auto removed = view.purge_video_cache(art.document(), art.stroke_active()); require(removed && *removed >= 2, "Video frame caches were not removed");
    require(old.expired(), "An unused video frame remains retained after purge");
    require(tile(take(tree->drawing_snapshot({160,160})))->rgba()[2] == 255, "Purge interrupted the displayed frame");
    require(view.purge_video_cache(art.document(), art.stroke_active()) == std::optional<std::size_t>{0}, "Repeated purge was not idempotent");
    view.set_frame(0); auto restored = tile(take(tree->drawing_snapshot({160,160})));
    require(restored->rgba()[0] == 255 && view.viewport().uploads > before_uploads, "A purged frame was not regenerated");
    require(art.snapshot() == bytes && art.revision() == revision && art.history_generation() == history,
            "Cache purge modified document, revision or history");
    require(view.begin_quick_mask(), "Cannot prepare an active canvas interaction");
    require(!view.purge_video_cache(art.document(), art.stroke_active()), "An active quick-mask interaction was not protected");
    require(view.commit_quick_mask(), "Cannot finish the quick-mask interaction");
    Artwork still(directory.path()); require(still.create(4,2), "Cannot prepare still document");
    require(view.switch_document(still), "Cannot switch to a still document");
    require(view.purge_video_cache(still.document(), still.stroke_active()) == std::optional<std::size_t>{0}, "Still-image cache was purged as video");
    std::cout << "VIDEO_CACHE_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }

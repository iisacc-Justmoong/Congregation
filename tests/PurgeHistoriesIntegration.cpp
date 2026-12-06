#include <Canvas/Artwork.h>
#include <Application/PurgeHistoryGuard.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Keep failures visible without mutating the evidence captured by the test.
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resources directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(), "cannot allocate test resources");
    Document document; document.extent = {8, 8};
    document.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(8, 8, 0xff112233U)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer", "Original"}, StaticSource{"pixels"}});
    Artwork artwork(directory.path());
    check(artwork.replace(std::move(document)), "cannot create fixture");
    check(artwork.apply_selection_mask(RasterMask{{8, 8}, std::vector<std::uint8_t>(64, 127)}),
          "cannot select fixture pixels");
    const auto source = directory.path() / "saved.iisc";
    check(artwork.save(source), "cannot save fixture");
    const auto saved = iiFileProvider::native::File::read(source);
    check(artwork.rename("layer", "First") && artwork.rename("layer", "Second") && artwork.undo(),
          "cannot prepare undo and redo");
    const auto before = artwork.snapshot();
    const auto selection = artwork.selection_mask_handle();
    const auto revision = artwork.revision();
    const auto generation = artwork.history_generation();
    const HistoryPurgeTicket ticket{artwork.recovery(), generation};
    check(history_purge_request_is_current(ticket, artwork.recovery(), generation, false) &&
          !history_purge_request_is_current(ticket, artwork.recovery(), generation + 1, false) &&
          !history_purge_request_is_current(ticket, directory.path() / "other.iisc", generation, false) &&
          !history_purge_request_is_current(ticket, artwork.recovery(), generation, true),
          "the confirmation guard accepted a stale document, history or active interaction");
    check(artwork.can_undo() && artwork.can_redo() && artwork.history_bytes() > 0,
          "fixture lacks both history directions");
    check(artwork.purge_histories(), "cannot purge histories");
    check(artwork.snapshot() == before && artwork.revision() == revision &&
          artwork.selection_mask_handle() == selection && artwork.selected() == "layer" &&
          iiFileProvider::native::File::read(source) == saved,
          "purge modified the document, selection, revision or saved source");
    check(!artwork.can_undo() && !artwork.can_redo() && artwork.history_bytes() == 0 &&
          artwork.history_generation() != generation && !artwork.undo() && !artwork.redo(),
          "purge retained an undo or redo entry");
    const auto empty_generation = artwork.history_generation();
    check(artwork.purge_histories() && artwork.history_generation() == empty_generation,
          "repeated empty purge changed state");
    check(artwork.rename("layer", "After") && artwork.undo() && artwork.snapshot() == before,
          "a new edit after purge was not independently undoable");

    BitmapBrush brush; brush.size = 2; brush.argb = 0xffabcdefU;
    check(artwork.begin({3, 3}, 1, brush), "cannot begin a test stroke");
    const auto active_generation = artwork.history_generation();
    const auto bytes = artwork.history_bytes();
    check(!artwork.purge_histories() && artwork.stroke_active() &&
          artwork.history_generation() == active_generation && artwork.history_bytes() == bytes,
          "purge changed history during an active stroke");
    artwork.cancel();
    std::cout << "PURGE_HISTORIES_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

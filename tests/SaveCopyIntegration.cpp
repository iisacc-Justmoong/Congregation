#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
// The test owns its temporary directory and never accesses a native window.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}
int main(int argc, char** argv) try {
    require(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(), "cannot create save-copy fixture");
    const auto root = temporary.path();
    const auto source = root / "source.iisc";
    const auto copy = root / "copy.iisc";
    Artwork art(root);
    require(art.create(32, 24) && art.save(source) && art.add_layer(),
            "cannot create a changed source document");
    require(art.set_selection(iiSharedCanvas::SelectionGeometry::Rectangle, {1,1}, {8,9}),
            "cannot create the session selection");
    const auto original_disk = iiFileProvider::native::File::read(source);
    const auto document = art.snapshot();
    const auto revision = art.revision();
    const auto selected = art.selected();
    const auto mask = art.selection_mask_handle();
    const auto undo = art.can_undo(), redo = art.can_redo();
    const bool saved = art.save_copy(copy);
    if (!saved) throw std::runtime_error("cannot save a native copy: " + art.error());
    require(iiFileProvider::native::File::read(copy) == document &&
            iiFileProvider::native::File::read(source) == original_disk,
            "copy did not contain the current document or changed its source");
    require(art.source() == source && art.snapshot() == document && art.revision() == revision &&
            art.selected() == selected && art.selection_mask_handle() == mask &&
            art.can_undo() == undo && art.can_redo() == redo,
            "saving a copy changed document identity, selection or history");

    require(!art.save_copy(source) && !art.save_copy(art.recovery()) &&
            iiFileProvider::native::File::read(source) == original_disk,
            "saving a copy overwrote the source or working file");
    std::error_code error;
    const auto hardlink = root / "source-hardlink.iisc";
    fs::create_hard_link(source, hardlink, error);
    if (!error)
        require(!art.save_copy(hardlink) && iiFileProvider::native::File::read(source) == original_disk,
                "saving through a hard link overwrote the source");
    const auto symbolic = root / "source-symbolic.iisc";
    error.clear(); fs::create_symlink(source, symbolic, error);
    if (!error)
        require(!art.save_copy(symbolic) && iiFileProvider::native::File::read(source) == original_disk,
                "saving through a symbolic link overwrote the source");
    const auto other = root / "other.iisc";
    const auto other_symbolic = root / "other-symbolic.iisc";
    iiFileProvider::native::File::write(other, "protected");
    error.clear(); fs::create_symlink(other, other_symbolic, error);
    if (!error)
        require(!art.save_copy(other_symbolic) && iiFileProvider::native::File::read(other) == "protected",
                "saving a copy followed an unrelated symbolic link");
    const auto unsupported = root / "unsupported.png";
    iiFileProvider::native::File::write(unsupported, "unchanged");
    require(!art.save_copy(unsupported) && iiFileProvider::native::File::read(unsupported) == "unchanged" &&
            art.source() == source && art.snapshot() == document && art.revision() == revision,
            "an unsupported copy format changed existing data");
    require(!art.save_copy(fs::path("relative.iisc")), "a relative copy destination was accepted");
#if !defined(_WIN32)
    const auto pipe = root / "special.iisc";
    if (::mkfifo(pipe.c_str(), 0600) == 0)
        require(!art.save_copy(pipe) && fs::is_fifo(fs::symlink_status(pipe)),
                "saving a copy replaced a special file");
#endif
    const auto extensionless = root / "extensionless";
    require(art.save_copy(extensionless) && iiFileProvider::native::File::read(extensionless) == document,
            "an explicit native destination without an extension could not be saved");
    const auto existing = root / "existing.iisc";
    iiFileProvider::native::File::write(existing, "old copy");
    require(art.save_copy(existing) && iiFileProvider::native::File::read(existing) == document &&
            iiFileProvider::native::File::read(source) == original_disk,
            "an explicit existing copy could not be atomically replaced");
    const auto blocker = root / "not-a-directory";
    iiFileProvider::native::File::write(blocker, "unchanged");
    require(!art.save_copy(blocker / "child.iisc") &&
            iiFileProvider::native::File::read(blocker) == "unchanged",
            "a failed copy modified a path component");

    require(art.undo() && art.redo() && art.snapshot() == document && art.source() == source,
            "saving a copy changed the existing undo/redo sequence");
    iiSharedCanvas::BitmapBrush brush; brush.argb = 0xff123456U; brush.size = 2;
    require(art.begin({2,2}, 1, brush), "cannot start a pending brush stroke");
    const auto pending = root / "pending.iisc";
    require(!art.save_copy(pending) && !fs::exists(pending), "saving accepted an unfinished stroke");
    art.cancel();
    const auto imported_source = root / "imported.png";
    require(art.export_image(imported_source, "png"), "cannot create imported-image fixture");
    const auto imported_bytes = iiFileProvider::native::File::read(imported_source);
    Artwork imported(root);
    require(imported.open(imported_source) && imported.source().empty(),
            "cannot open a source without a native save path");
    const auto imported_alias = root / "imported-alias.iisc";
    error.clear(); fs::create_hard_link(imported_source, imported_alias, error);
    if (!error)
        require(!imported.save_copy(imported_alias) &&
                iiFileProvider::native::File::read(imported_source) == imported_bytes,
                "save-copy accepted a hard link to an imported source");
    std::cout << "SAVE_COPY_INTEGRATION_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

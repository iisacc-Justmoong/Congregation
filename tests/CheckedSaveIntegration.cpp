#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create save resources");
    const auto path = directory.path() / "source.iisc";
    Artwork artwork(directory.path());
    check(artwork.create(16, 12) && artwork.add_layer("First edit"), "cannot create the document");
    const auto content = artwork.snapshot();
    const auto revision = artwork.revision();
    check(artwork.save_checked(path, std::nullopt) && artwork.source() == path && artwork.snapshot() == content &&
          artwork.revision() == revision && artwork.can_undo(), "exclusive save changed content or history");
    const auto original = iiFileProvider::native::File::read(path);
    check(artwork.add_layer("Second edit"), "cannot edit the saved document");
    const auto edited = artwork.snapshot();
    check(!artwork.save_checked(path, std::nullopt) && iiFileProvider::native::File::read(path) == original &&
          artwork.snapshot() == edited, "exclusive save overwrote an existing destination");
    check(artwork.save_checked(path, original) && iiFileProvider::native::File::read(path) != original &&
          artwork.snapshot() == edited && artwork.can_undo(), "conditional save failed or changed editing state");
    const auto last_saved = iiFileProvider::native::File::read(path);
    check(last_saved == edited, "checked save bytes do not match the committed snapshot");
    const std::string external = "another process changed this file";
    iiFileProvider::native::File::write(path, external);
    check(!artwork.save_checked(path, last_saved) && iiFileProvider::native::File::read(path) == external &&
          artwork.source() == path && artwork.snapshot() == edited,
          "a stale save overwrote external content or changed the document");
    const auto second = directory.path() / "chosen.iisc";
    const std::string confirmed = "previous bytes explicitly selected by the host";
    iiFileProvider::native::File::write(second, confirmed);
    check(artwork.save_checked(second, confirmed) && artwork.source() == second &&
          iiFileProvider::native::File::read(second) != confirmed, "confirmed Save As did not associate the new source");
    const auto link = directory.path() / "link.iisc";
    std::error_code error; fs::create_symlink(second, link, error);
    if (!error) {
        const auto before = iiFileProvider::native::File::read(second);
        check(!artwork.save_checked(link, before) && artwork.source() == second &&
              iiFileProvider::native::File::read(second) == before && fs::is_symlink(fs::symlink_status(link)),
              "conditional save followed or replaced a symbolic link");
    }
    std::cout << "CHECKED_SAVE_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

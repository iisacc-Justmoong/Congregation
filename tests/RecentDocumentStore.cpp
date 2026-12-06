#include <Application/RecentDocumentStore.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::string utf8(const fs::path& value) {
    const auto bytes = value.generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create recent-store resources");
    const auto store = directory.path() / "recent.json";
    const auto one = utf8(directory.path() / fs::path(u8"한글 document.iisc"));
    const auto two = utf8(directory.path() / "missing.png");
    RecentStoreRequest request; request.store = store;
    auto result = execute_recent_store(request);
    check(bool(result) && result->paths.empty() && !result->original && !fs::exists(store),
          "reading an absent store must not create it");
    request.operation = RecentStoreOperation::write;
    request.paths = {one, two}; request.original = result->original;
    result = execute_recent_store(request);
    check(bool(result) && result->paths == request.paths && result->original && fs::is_regular_file(store),
          "cannot exclusively create a recent list with Unicode and missing paths");
    const auto first_version = *result->original;
    request.operation = RecentStoreOperation::read;
    result = execute_recent_store(request);
    check(bool(result) && result->paths == std::vector<std::string>{one, two} && *result->original == first_version,
          "reloading changed recent order or paths");
    request.operation = RecentStoreOperation::write;
    request.original = result->original;
    request.paths = {two, one};
    const auto concurrent = std::string{"{\"version\":1,\"paths\":[]}"};
    iiFileProvider::native::File::write(store, concurrent);
    result = execute_recent_store(request);
    check(!result && iiFileProvider::native::File::read(store) == concurrent,
          "a stale observation overwrote a concurrent update");
    request.operation = RecentStoreOperation::read;
    result = execute_recent_store(request);
    check(bool(result) && result->paths.empty(), "cannot read the concurrent update");
    request.operation = RecentStoreOperation::write;
    request.original = result->original; request.paths = {one, one};
    check(!execute_recent_store(request) && iiFileProvider::native::File::read(store) == concurrent,
          "duplicate paths changed the existing store");
    request.paths = {"relative.iisc"};
    check(!execute_recent_store(request) && iiFileProvider::native::File::read(store) == concurrent,
          "a relative path changed the existing store");
    request.paths.assign(21, one);
    check(!execute_recent_store(request) && iiFileProvider::native::File::read(store) == concurrent,
          "an overlong list changed the existing store");
    iiFileProvider::native::File::write(store, "invalid json");
    request.operation = RecentStoreOperation::read;
    check(!execute_recent_store(request) && iiFileProvider::native::File::read(store) == "invalid json",
          "invalid stored data was silently replaced");
    const auto link = directory.path() / "link.json";
    std::error_code error;
    fs::create_symlink(store, link, error);
    if (!error) {
        request.store = link;
        check(!execute_recent_store(request) && fs::is_symlink(fs::symlink_status(link)),
              "a symbolic-link store was followed or replaced");
        iiFileProvider::native::File::write(store, concurrent);
        request.operation = RecentStoreOperation::write; request.original = concurrent; request.paths = {one};
        check(!execute_recent_store(request) && iiFileProvider::native::File::read(store) == concurrent &&
              fs::is_symlink(fs::symlink_status(link)), "writing through a symbolic link changed its target");
    }
    std::cout << "RECENT_DOCUMENT_STORE_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

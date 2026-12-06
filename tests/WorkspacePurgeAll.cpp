#include <Application/ClipboardImageCache.h>
#include <Application/PurgeAll.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
ClipboardImageFingerprint fingerprint(char c) { return {"image/png", std::string(64, c), 16}; }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create Purge All resources");
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest request; request.operation = WorkspaceOperation::create; request.id = "first";
    request.width = request.height = 8;
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create first document");
    auto* first = active_workspace_artwork(workspace);
    check(first && first->add_layer("first change"), "cannot create first history");
    request.id = "second";
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create second document");
    auto* second = active_workspace_artwork(workspace);
    check(second && second->add_layer("second change") && second->add_layer("redo") && second->undo(),
          "cannot create second history");
    ClipboardImageCache cache;
    cache.image = prepare_clipboard_image(::makeRasterLayer(2, 2, 0xff010203U), fingerprint('a'), 64);
    check(bool(cache.image), "cannot create owned clipboard image");
    auto ticket = prepare_purge_all(workspace, cache.image->fingerprint, false, false);
    check(ticket && ticket->history.documents.size() == 2 && ticket->history.any_history,
          "cannot capture all open histories and the owned clipboard");
    check(!validate_purge_all(workspace, *ticket, fingerprint('b'), false, false) &&
          !validate_purge_all(workspace, *ticket, std::nullopt, false, false) &&
          !validate_purge_all(workspace, *ticket, cache.image->fingerprint, true, false) &&
          !validate_purge_all(workspace, *ticket, cache.image->fingerprint, false, true) &&
          first->can_undo() && second->can_undo() && second->can_redo() && cache.image,
          "stale clipboard or active input allowed a partial purge");
    check(first->add_layer("changed after confirmation"), "cannot change captured history");
    check(!validate_purge_all(workspace, *ticket, cache.image->fingerprint, false, false) &&
          first->can_undo() && second->can_undo() && cache.image,
          "stale document history allowed a partial purge");
    ticket = prepare_purge_all(workspace, cache.image->fingerprint, false, false);
    check(bool(ticket), "cannot recapture Purge All request");
    request.id = "third";
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create third document");
    auto* third = active_workspace_artwork(workspace);
    check(third && third->add_layer("third change") &&
          !validate_purge_all(workspace, *ticket, cache.image->fingerprint, false, false) &&
          first->can_undo() && second->can_undo() && third->can_undo() && cache.image,
          "changed document ownership allowed a partial purge");
    check(!prepare_purge_all(workspace, cache.image->fingerprint, true, false) &&
          !prepare_purge_all(workspace, cache.image->fingerprint, false, true),
          "an active input or pending decision opened a confirmation");
    ticket = prepare_purge_all(workspace, cache.image->fingerprint, false, false);
    check(bool(ticket), "cannot capture stable workspace");
    const auto one = first->snapshot(), two = second->snapshot(), three = third->snapshot();
    const auto r1 = first->revision(), r2 = second->revision(), r3 = third->revision();
    check(bool(validate_purge_all(workspace, *ticket, cache.image->fingerprint, false, false)) &&
          bool(execute_workspace_history_purge(workspace, ticket->history)), "cannot purge stable histories");
    check(purge_clipboard_image(cache) >= 4 * sizeof(std::uint32_t) && !cache.image &&
          !first->can_undo() && !second->can_undo() && !second->can_redo() && !third->can_undo() &&
          first->snapshot() == one && second->snapshot() == two && third->snapshot() == three &&
          first->revision() == r1 && second->revision() == r2 && third->revision() == r3,
          "purge changed document content or left owned data");
    ticket = prepare_purge_all(workspace, std::nullopt, false, false);
    check(ticket && !ticket->history.any_history &&
          bool(validate_purge_all(workspace, *ticket, std::nullopt, false, false)) &&
          bool(execute_workspace_history_purge(workspace, ticket->history)) && purge_clipboard_image(cache) == 0,
          "empty Purge All was not a successful no-op");
    std::cout << "WORKSPACE_PURGE_ALL_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }

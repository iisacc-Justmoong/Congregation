#include <Application/WorkspaceHistoryPurge.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create history purge resources");
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest request; request.operation = WorkspaceOperation::create; request.id = "first"; request.width = request.height = 8;
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create first document");
    auto* first = active_workspace_artwork(workspace);
    check(first && first->add_layer("First change") &&
          first->set_selection(iiSharedCanvas::SelectionGeometry::Rectangle, {0,0}, {4,4}),
          "cannot create first history and selection");
    request.id = "second";
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create second document");
    auto* second = active_workspace_artwork(workspace);
    check(second && second != first && second->add_layer("Second change") &&
          second->add_layer("Second redo") && second->undo() && second->can_redo(),
          "cannot create second undo and redo histories");
    auto ticket = prepare_workspace_history_purge(workspace);
    check(ticket && ticket->documents.size() == 2 && ticket->any_history, "cannot capture both document histories");
    check(first->add_layer("Changed after prompt"), "cannot create stale confirmation fixture");
    check(!execute_workspace_history_purge(workspace, *ticket) && first->can_undo() && second->can_undo(),
          "a stale history confirmation cleared one or more documents");
    ticket = prepare_workspace_history_purge(workspace);
    check(bool(ticket), "cannot recapture history confirmation");
    request.id = "third";
    check(execute_document_workspace(workspace, request).error.empty(), "cannot create third document");
    auto* third = active_workspace_artwork(workspace);
    check(third && third->add_layer("Third change"), "cannot create third history");
    check(!execute_workspace_history_purge(workspace, *ticket) && first->can_undo() && second->can_undo() && third->can_undo(),
          "a newly opened document did not invalidate the whole confirmation");
    ticket = prepare_workspace_history_purge(workspace);
    check(bool(ticket), "cannot capture all three documents");
    iiSharedCanvas::BitmapBrush brush; brush.size = 2; brush.argb = 0xffabcdefU;
    check(third->begin({3, 3}, 1, brush), "cannot begin test stroke");
    check(!execute_workspace_history_purge(workspace, *ticket) && first->can_undo() && second->can_undo() && third->can_undo(),
          "an active stroke allowed a partial history purge");
    third->cancel();
    ticket = prepare_workspace_history_purge(workspace);
    check(ticket && ticket->documents.size() == 3, "cannot capture after cancelling the stroke");
    auto detached = std::move(workspace.documents[1].artwork);
    check(!prepare_workspace_history_purge(workspace) && !execute_workspace_history_purge(workspace, *ticket) &&
          first->can_undo() && detached->can_undo() && third->can_undo(),
          "an unavailable document allowed a partial history purge");
    workspace.documents[1].artwork = std::move(detached);
    WorkspaceRequest close; close.operation = WorkspaceOperation::close; close.id = "third";
    const auto pending = execute_document_workspace(workspace, close);
    check(pending.session.effect.kind == ii::document::EffectKind::decide_close &&
          !prepare_workspace_history_purge(workspace) && !execute_workspace_history_purge(workspace, *ticket) &&
          first->can_undo() && second->can_undo() && third->can_undo(),
          "a pending close allowed a partial history purge");
    WorkspaceRequest cancel; cancel.operation = WorkspaceOperation::decide;
    cancel.token = pending.session.effect.token; cancel.decision = ii::document::Decision::cancel;
    check(execute_document_workspace(workspace, cancel).session.status == ii::document::Status::cancelled,
          "cannot cancel the pending close");
    ticket = prepare_workspace_history_purge(workspace);
    check(bool(ticket), "cannot capture after the close was cancelled");
    const auto one = first->snapshot(), two = second->snapshot(), three = third->snapshot();
    const auto r1 = first->revision(), r2 = second->revision(), r3 = third->revision();
    const auto selection = first->selection_mask_handle();
    check(bool(execute_workspace_history_purge(workspace, *ticket)), "cannot purge all histories");
    check(!first->can_undo() && !second->can_undo() && !third->can_undo() && !second->can_redo() &&
          first->snapshot() == one && second->snapshot() == two && third->snapshot() == three &&
          first->revision() == r1 && second->revision() == r2 && third->revision() == r3 &&
          first->selection_mask_handle() == selection, "purging changed documents or left a history branch");
    ticket = prepare_workspace_history_purge(workspace);
    check(ticket && !ticket->any_history && bool(execute_workspace_history_purge(workspace, *ticket)),
          "an empty multi-document history was not a successful no-op");
    check(first->add_layer("After purge") && first->undo(), "editing after purge did not create usable history");
    std::cout << "WORKSPACE_HISTORY_PURGE_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}

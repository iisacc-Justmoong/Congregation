#include <Application/DocumentWindow.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace ii::document;
namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory resources(std::filesystem::path{argv[1]});
    check(resources.isValid(), "cannot create window test resources");
    Artwork fallback(resources.path());
    check(fallback.create(2, 2), "cannot prepare an empty-window placeholder");
    CanvasView view(fallback); view.resize({0, 0, 300, 200});
    Artwork* active = &fallback;
    DocumentWorkspaceState workspace(resources.path());
    WorkspaceRequest request; request.operation = WorkspaceOperation::create;
    request.id = "one"; request.width = 20; request.height = 10;
    auto result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && active == active_workspace_artwork(workspace) && active != &fallback,
          "creating a document did not bind the canvas to it");
    auto* first = active;
    check(first->add_layer("Edited first"), "cannot edit the first canvas");
    const auto first_bytes = first->snapshot();
    request.id = "two"; request.width = 10; request.height = 20;
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && active == active_workspace_artwork(workspace) && active != first &&
          first->snapshot() == first_bytes && first->can_undo(), "switching lost the first document");
    auto* second = active;
    request = {}; request.operation = WorkspaceOperation::activate; request.id = "one";
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && active == first, "cannot restore the first document");
    check(view.begin_quick_mask(), "cannot prepare pending input");
    request.id = "two";
    result = execute_document_window(workspace, request, view, fallback, active);
    check(!result.error.empty() && result.session.active == "one" && active == first && view.quick_mask_active(),
          "pending input did not block the session before switching");
    check(view.commit_quick_mask(), "cannot finish pending input");
    request = {}; request.operation = WorkspaceOperation::close; request.id = "one";
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && result.session.status == Status::pending && active == first,
          "dirty close did not preserve the canvas during the decision");
    request = {}; request.operation = WorkspaceOperation::decide; request.decision = Decision::discard;
    request.token = result.session.effect.token;
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && result.session.status == Status::completed && active == second &&
          result.closed_documents.size() == 1 && result.closed_documents.front().artwork.get() == first,
          "discard did not retain the former canvas until the new one was bound");
    request = {}; request.operation = WorkspaceOperation::close; request.id = "two";
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.session.status == Status::pending, "untitled document did not require a decision");
    request = {}; request.operation = WorkspaceOperation::decide; request.decision = Decision::discard;
    request.token = result.session.effect.token;
    result = execute_document_window(workspace, request, view, fallback, active);
    check(result.error.empty() && result.session.status == Status::completed && active == &fallback &&
          workspace.documents.empty() && result.closed_documents.front().artwork.get() == second,
          "closing the final canvas did not return to a safe empty window");

    auto startup = std::make_unique<Artwork>(resources.path());
    check(startup->create(7, 9), "cannot prepare the original startup canvas");
    auto* startup_pointer = startup.get();
    CanvasView startup_view(*startup); startup_view.resize({0, 0, 300, 200});
    Artwork* startup_active = startup.get();
    DocumentWorkspaceState startup_workspace(resources.path());
    request = {}; request.operation = WorkspaceOperation::adopt; request.id = "startup";
    request.adopted_artwork = &startup; request.adopted_dirty = true;
    result = execute_document_window(startup_workspace, request, startup_view, fallback, startup_active);
    check(result.error.empty() && !startup && startup_active == startup_pointer &&
          active_workspace_artwork(startup_workspace) == startup_pointer,
          "the existing startup canvas could not transfer into the workspace");
    request = {}; request.operation = WorkspaceOperation::close; request.id = "startup";
    result = execute_document_window(startup_workspace, request, startup_view, fallback, startup_active);
    check(result.session.status == Status::pending, "adopted startup changes were not protected");
    request = {}; request.operation = WorkspaceOperation::decide; request.decision = Decision::discard;
    request.token = result.session.effect.token;
    result = execute_document_window(startup_workspace, request, startup_view, fallback, startup_active);
    check(result.error.empty() && startup_active == &fallback && startup_workspace.documents.empty(),
          "closing an adopted startup canvas did not safely bind the fallback");
    std::cout << "DOCUMENT_WINDOW_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

#include <Application/DocumentWorkspace.h>
#include <iiFileProvider>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace ii::document;
namespace fs = std::filesystem;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
WorkspaceResult run(DocumentWorkspaceState& state, WorkspaceOperation operation,
                    std::string id = {}, fs::path path = {}) {
    WorkspaceRequest request; request.operation = operation; request.id = std::move(id); request.path = std::move(path);
    return execute_document_workspace(state, request);
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::u8path(argv[1]));
    check(directory.isValid(), "cannot create document workspace resources");
    const auto first = directory.path() / "first.iisc", second = directory.path() / "second.iisc";
    {
        Artwork fixture(directory.path());
        check(fixture.create(12, 10) && fixture.save(first), "cannot create first source");
        check(fixture.create(14, 9) && fixture.save(second), "cannot create second source");
    }
    const auto first_bytes = iiFileProvider::native::File::read(first);
    const auto second_bytes = iiFileProvider::native::File::read(second);
    {
        // A placed vector source may only enter the editor through a disclosed
        // raster-cache conversion; the PSD bytes remain an untouched source.
        using namespace iiSharedCanvas;
        iiSharedCanvas::Document vector; vector.extent = {4, 3};
        VectorPath path; path.commands = {MoveTo{{0, 0}}, LineTo{{3, 0}}, LineTo{{3, 2}}, ClosePath{}};
        path.fill = SolidPaint{0xffff8040U};
        vector.assets.emplace_back(VectorAsset{"vector", {4, 3}, {path}});
        vector.layers.emplace_back(StaticVectorLayer{{"vector-layer", "Vector"}, StaticSource{"vector"}});
        const auto psd = encodePsd(vector);
        check(psd.ok(), "cannot prepare a vector Smart Object PSD");
        const auto psd_path = directory.path() / "vector.psd";
        const std::string bytes(reinterpret_cast<const char*>(psd.bytes.data()), psd.bytes.size());
        iiFileProvider::native::File::create(psd_path, bytes);
        DocumentWorkspaceState imported_workspace(directory.path());
        const auto imported = run(imported_workspace, WorkspaceOperation::open, "vector", psd_path);
        check(imported.error.empty() && imported.session.active == "vector" && !imported.warnings.empty(),
              "Smart Object cache conversion did not report its loss to the workspace owner");
        check(std::any_of(imported.warnings.begin(), imported.warnings.end(),
                  [](const std::string& warning) { return warning.find("raster") != std::string::npos; }) &&
              iiFileProvider::native::File::read(psd_path) == bytes,
              "Smart Object source or conversion warning was not preserved");
        auto* opened = active_workspace_artwork(imported_workspace);
        check(opened && opened->document().layers.size() == 1 &&
              std::holds_alternative<StaticBitmapLayer>(opened->document().layers.front()),
              "the placed Smart Object cache was not exposed as a raster layer");
    }
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest recent; recent.operation = WorkspaceOperation::restore_recent;
    recent.recent = {(directory.path() / "old-missing.iisc").string(), second.string()};
    auto restored = execute_document_workspace(workspace, recent);
    check(restored.error.empty() && restored.session.recent == recent.recent && workspace.documents.empty(),
          "the stored recent list was not restored without opening files");
    auto result = run(workspace, WorkspaceOperation::open, "first", first);
    check(result.error.empty() && result.session.active == "first" && result.session.documents.size() == 1,
          "first source was not opened");
    check(result.session.recent.size() == 3 && result.session.recent[1] == recent.recent[0],
          "successful open did not preserve the prior recent list");
    auto* one = active_workspace_artwork(workspace);
    check(one && one->add_layer("First edit"), "cannot edit first document");
    const auto first_edit = one->snapshot();
    result = run(workspace, WorkspaceOperation::open, "second", second);
    check(result.error.empty() && result.session.active == "second" && result.session.documents.size() == 2,
          "opening a second document did not preserve the first");
    auto* two = active_workspace_artwork(workspace);
    check(two && two != one && two->add_layer("Second edit"), "cannot edit second document");
    const auto second_edit = two->snapshot();
    result = run(workspace, WorkspaceOperation::activate, "first");
    check(result.error.empty() && active_workspace_artwork(workspace) == one && one->snapshot() == first_edit && one->can_undo(),
          "switching documents lost content or undo history");
    const auto missing = run(workspace, WorkspaceOperation::open, "missing", directory.path() / "missing.iisc");
    check(!missing.error.empty() && active_workspace_artwork(workspace) == one && workspace.documents.size() == 2,
          "failed open changed the active workspace");
    const auto alias = directory.path() / "first-alias.iisc";
    fs::create_hard_link(first, alias);
    result = run(workspace, WorkspaceOperation::open, "alias", alias);
    check(result.error.empty() && result.session.active == "first" && workspace.documents.size() == 2 &&
          result.session.recent.front() == fs::canonical(first).string(),
          "opening a hard-link alias duplicated an existing document");
    check(one->undo(), "cannot undo the first edit");
    result = run(workspace, WorkspaceOperation::close, "first");
    check(result.error.empty() && result.session.status == Status::completed && result.session.active == "second" &&
          active_workspace_artwork(workspace) == two && two->snapshot() == second_edit,
          "undo to the saved content was not recognized as clean");
    check(result.closed_documents.size() == 1 && result.closed_documents.front().artwork.get() == one &&
          one->snapshot().size() > 0,
          "closed document must remain owned until its view has detached");
    result = run(workspace, WorkspaceOperation::close, "second");
    check(result.error.empty() && result.session.status == Status::pending &&
          result.session.effect.kind == EffectKind::decide_close, "dirty document did not request a decision");
    const auto old_token = result.session.effect.token;
    check(two->add_layer("Changed during prompt"), "cannot edit while a decision is pending");
    check(run(workspace, WorkspaceOperation::synchronize, "second").error.empty(), "cannot report pending edit");
    WorkspaceRequest decision; decision.operation = WorkspaceOperation::decide;
    decision.token = old_token; decision.decision = Decision::discard;
    result = execute_document_workspace(workspace, decision);
    check(result.session.status == Status::changed && active_workspace_artwork(workspace) == two,
          "stale discard closed a document with unseen edits");
    result = run(workspace, WorkspaceOperation::close, "second");
    decision.token = result.session.effect.token; decision.decision = Decision::cancel;
    check(execute_document_workspace(workspace, decision).session.status == Status::cancelled &&
          active_workspace_artwork(workspace) == two, "cancel did not preserve the document");
    result = run(workspace, WorkspaceOperation::close, "second");
    decision.token = result.session.effect.token; decision.decision = Decision::discard;
    result = execute_document_workspace(workspace, decision);
    check(result.session.status == Status::completed && result.session.documents.empty() && !active_workspace_artwork(workspace),
          "explicit discard did not close the last document");
    WorkspaceRequest create; create.operation = WorkspaceOperation::create;
    create.id = "untitled"; create.width = 11; create.height = 8;
    result = execute_document_workspace(workspace, create);
    check(result.error.empty() && result.session.active == "untitled" && result.session.documents.size() == 1 &&
          result.session.documents.front().dirty && result.session.documents.front().path.empty(),
          "new untitled content must require an explicit save or discard");
    auto* untitled = active_workspace_artwork(workspace);
    const auto saved_path = directory.path() / "new.iisc";
    const auto save_revision = result.session.documents.front().revision;
    check(untitled && untitled->save(saved_path) && untitled->add_layer("After saving"),
          "cannot prepare a save followed by a later edit");
    WorkspaceRequest saved; saved.operation = WorkspaceOperation::mark_saved;
    saved.id = "untitled"; saved.path = saved_path; saved.expected_revision = save_revision;
    result = execute_document_workspace(workspace, saved);
    check(result.error.empty() && result.session.status == Status::changed && result.session.documents.front().dirty,
          "a save acknowledgement concealed a later edit");
    saved.expected_revision = result.session.documents.front().revision;
    check(untitled->save(saved_path), "cannot save the newer edit");
    result = execute_document_workspace(workspace, saved);
    check(result.error.empty() && result.session.status == Status::completed && !result.session.documents.front().dirty &&
          !result.session.documents.front().path.empty(), "a successful save did not record the saved content");
    create.id = "other";
    result = execute_document_workspace(workspace, create);
    check(result.error.empty() && result.session.documents.size() == 2, "cannot create a second untitled document");
    result = run(workspace, WorkspaceOperation::close_all);
    check(result.error.empty() && result.session.status == Status::pending && result.session.closed.size() == 1 &&
          result.session.closed.front() == "untitled" && result.session.effect.document_id == "other" &&
          workspace.documents.size() == 1, "close all did not preserve its remaining dirty document");
    decision.token = result.session.effect.token; decision.decision = Decision::cancel;
    result = execute_document_workspace(workspace, decision);
    check(result.session.status == Status::cancelled && workspace.documents.size() == 1 && active_workspace_artwork(workspace),
          "cancelling close all did not preserve the remaining document");
    result = run(workspace, WorkspaceOperation::close_all);
    decision.token = result.session.effect.token; decision.decision = Decision::discard;
    result = execute_document_workspace(workspace, decision);
    check(result.session.status == Status::completed && workspace.documents.empty(), "close all did not finish after discard");
    auto existing = std::make_unique<Artwork>(directory.path());
    check(existing->open(first), "cannot prepare the already-open startup document");
    const auto* existing_pointer = existing.get();
    WorkspaceRequest adopt; adopt.operation = WorkspaceOperation::adopt; adopt.id = "startup";
    adopt.path = first; adopt.adopted_artwork = &existing; adopt.adopted_dirty = false;
    result = execute_document_workspace(workspace, adopt);
    check(result.error.empty() && result.session.status == Status::ok && !existing &&
          active_workspace_artwork(workspace) == existing_pointer && !result.session.documents.front().dirty &&
          !result.session.recent.empty(), "startup ownership and source were not adopted safely");
    auto duplicate = std::make_unique<Artwork>(directory.path());
    check(duplicate->create(5, 5), "cannot prepare duplicate adoption");
    adopt.adopted_artwork = &duplicate; adopt.path.clear(); adopt.adopted_dirty = true;
    result = execute_document_workspace(workspace, adopt);
    check(!result.error.empty() && duplicate && workspace.documents.size() == 1 &&
          active_workspace_artwork(workspace) == existing_pointer,
          "a failed adoption transferred ownership or changed the active document");
    result = run(workspace, WorkspaceOperation::close_all);
    check(result.error.empty() && result.session.status == Status::completed && workspace.documents.empty(),
          "adopted clean startup document did not close");
    check(iiFileProvider::native::File::read(first) == first_bytes &&
          iiFileProvider::native::File::read(second) == second_bytes, "document transitions changed a saved source");
    std::cout << "DOCUMENT_WORKSPACE_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}

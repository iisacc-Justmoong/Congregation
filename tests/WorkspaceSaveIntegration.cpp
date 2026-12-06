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
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
WorkspaceResult run(DocumentWorkspaceState& state, WorkspaceOperation operation,
                    std::string id = {}, fs::path path = {}) {
    WorkspaceRequest request; request.operation=operation; request.id=std::move(id); request.path=std::move(path);
    return execute_document_workspace(state, request);
}
std::uint64_t revision(const WorkspaceResult& result, const std::string& id) {
    const auto found=std::ranges::find(result.session.documents,id,&Document::id);
    if (found==result.session.documents.end()) throw std::runtime_error("document metadata missing");
    return found->revision;
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(), "cannot create workspace save resources");
    const auto first = directory.path()/"first.iisc", second = directory.path()/"second.iisc";
    {
        Artwork fixture(directory.path());
        check(fixture.create(8, 8) && fixture.save(first) && fixture.create(9, 9) && fixture.save(second),
              "cannot prepare saved document fixtures");
    }
    const auto original = iiFileProvider::native::File::read(first);
    const auto other_bytes = iiFileProvider::native::File::read(second);
    DocumentWorkspaceState workspace(directory.path());
    check(run(workspace,WorkspaceOperation::open,"one",first).error.empty(), "cannot open first fixture");
    auto* one=active_workspace_artwork(workspace);
    check(one && one->add_layer("First edit") && run(workspace,WorkspaceOperation::open,"two",second).error.empty(),
          "cannot prepare two independent documents");
    auto synced=run(workspace,WorkspaceOperation::synchronize);
    WorkspaceRequest save; save.operation=WorkspaceOperation::save; save.id="one";
    save.expected_revision=revision(synced,"one");
    const std::string external="outside edit";
    iiFileProvider::native::File::write(first,external);
    auto result=execute_document_workspace(workspace,save);
    check(!result.error.empty() && iiFileProvider::native::File::read(first)==external &&
          workspace.documents.size()==2 && one->can_undo(), "save overwrote an external edit");
    iiFileProvider::native::File::write(first,original);
    result=execute_document_workspace(workspace,save);
    check(result.error.empty() && result.session.status==Status::completed &&
          !result.session.documents.front().dirty && iiFileProvider::native::File::read(first)!=original,
          "checked save did not record the saved document");
    const auto saved_bytes=iiFileProvider::native::File::read(first);
    check(one->add_layer("Later edit"), "cannot prepare an edit after saving");
    result=execute_document_workspace(workspace,save);
    check(result.session.status==Status::changed && iiFileProvider::native::File::read(first)==saved_bytes,
          "stale save authorization concealed a later edit");
    synced=run(workspace,WorkspaceOperation::synchronize);
    save.expected_revision=revision(synced,"one"); save.path=second; save.allow_replace=true;
    result=execute_document_workspace(workspace,save);
    check(!result.error.empty() && iiFileProvider::native::File::read(second)==other_bytes,
          "Save As overwrote another open document");
    const auto occupied=directory.path()/"occupied.iisc";
    const std::string previously_confirmed="the file the user agreed to replace";
    iiFileProvider::native::File::write(occupied,previously_confirmed);
    save.path=occupied; save.allow_replace=true;
    save.replacement_digest=iiFileProvider::native::sha256(previously_confirmed);
    iiFileProvider::native::File::write(occupied,"a different newer file");
    result=execute_document_workspace(workspace,save);
    check(!result.error.empty() && iiFileProvider::native::File::read(occupied)=="a different newer file",
          "a stale replacement decision overwrote a later file");
    check(iiFileProvider::native::File::remove(occupied), "cannot simulate a removed destination");
    result=execute_document_workspace(workspace,save);
    check(!result.error.empty() && !fs::exists(occupied), "a removed confirmed destination was recreated");
    iiFileProvider::native::File::write(occupied,previously_confirmed);
    result=execute_document_workspace(workspace,save);
    check(result.error.empty() && result.session.status==Status::completed && one->source()==occupied &&
          iiFileProvider::native::File::read(occupied)!=previously_confirmed,
          "an unchanged, explicitly confirmed destination was not saved");
    const auto copy=directory.path()/"renamed.iisc";
    save.path=copy; save.allow_replace=false;
    result=execute_document_workspace(workspace,save);
    check(result.error.empty() && result.session.status==Status::completed && one->source()==copy &&
          fs::is_regular_file(copy), "checked Save As did not associate the new file");
    check(one->add_layer("Before close"), "cannot prepare close save");
    result=run(workspace,WorkspaceOperation::close,"one");
    check(result.session.status==Status::pending, "dirty close did not ask for a decision");
    WorkspaceRequest decision; decision.operation=WorkspaceOperation::decide;
    decision.decision=Decision::save; decision.token=result.session.effect.token;
    result=execute_document_workspace(workspace,decision);
    check(result.session.status==Status::pending && result.session.effect.kind==EffectKind::save,
          "save decision did not request an explicit write");
    save.path.clear(); save.token=result.session.effect.token; save.expected_revision=result.session.effect.revision;
    check(one->add_layer("During save"), "cannot prepare a newer edit during save");
    const auto before_stale=iiFileProvider::native::File::read(copy);
    result=execute_document_workspace(workspace,save);
    check(result.session.status==Status::changed && workspace.documents.size()==2 &&
          iiFileProvider::native::File::read(copy)==before_stale, "stale save closed or wrote a newer document");
    result=run(workspace,WorkspaceOperation::close,"one");
    decision.token=result.session.effect.token;
    result=execute_document_workspace(workspace,decision);
    save.token=result.session.effect.token; save.expected_revision=result.session.effect.revision;
    result=execute_document_workspace(workspace,save);
    check(result.error.empty() && result.session.status==Status::completed && workspace.documents.size()==1 &&
          result.closed_documents.size()==1 && result.closed_documents.front().id=="one",
          "successful close save did not release the confirmed document");
    std::cout << "WORKSPACE_SAVE_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

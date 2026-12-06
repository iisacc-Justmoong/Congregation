#include <Application/DocumentCloseGuard.h>
#include <iiFileProvider>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
}
int main(int argc,char** argv) try {
    check(argc==2,"test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(),"cannot create close resources");
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest request;request.operation=WorkspaceOperation::create;request.id="untitled";request.width=8;request.height=8;
    auto opened=execute_document_workspace(workspace,request);
    check(opened.error.empty() && opened.session.documents.size()==1,"cannot create dirty document");
    DocumentCloseGuard guard;
    check(execute_document_close_guard(guard,DocumentCloseEvent::request,{})==DocumentCloseAction::start,
          "a first close request did not begin the close queue");
    request={};request.operation=WorkspaceOperation::close_all;
    auto pending=execute_document_workspace(workspace,request);
    check(execute_document_close_guard(guard,DocumentCloseEvent::progress,pending)==DocumentCloseAction::wait,
          "dirty document did not defer window closure");
    check(execute_document_close_guard(guard,DocumentCloseEvent::request,{})==DocumentCloseAction::wait,
          "a repeated close request restarted an active queue");
    request={};request.operation=WorkspaceOperation::decide;request.token=pending.session.effect.token;
    request.decision=ii::document::Decision::cancel;
    auto cancelled=execute_document_workspace(workspace,request);
    check(execute_document_close_guard(guard,DocumentCloseEvent::progress,cancelled)==DocumentCloseAction::cancel &&
          workspace.documents.size()==1,"cancel did not keep the document and window open");
    check(execute_document_close_guard(guard,DocumentCloseEvent::request,{})==DocumentCloseAction::start,
          "cancelled close prevented a later request");
    request={};request.operation=WorkspaceOperation::close_all;
    pending=execute_document_workspace(workspace,request);
    check(execute_document_close_guard(guard,DocumentCloseEvent::progress,pending)==DocumentCloseAction::wait,
          "second dirty close did not wait");
    request={};request.operation=WorkspaceOperation::decide;request.token=pending.session.effect.token;
    request.decision=ii::document::Decision::discard;
    auto discarded=execute_document_workspace(workspace,request);
    check(execute_document_close_guard(guard,DocumentCloseEvent::progress,discarded)==DocumentCloseAction::allow &&
          workspace.documents.empty(),"confirmed final discard did not allow window closure");
    check(execute_document_close_guard(guard,DocumentCloseEvent::request,{})==DocumentCloseAction::start,
          "completed close left a stale guard");
    WorkspaceResult failed;failed.error="storage changed";failed.session.status=ii::document::Status::failed;
    check(execute_document_close_guard(guard,DocumentCloseEvent::progress,failed)==DocumentCloseAction::cancel,
          "save failure incorrectly allowed window closure");
    std::cout<<"DOCUMENT_CLOSE_GUARD_OK\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }

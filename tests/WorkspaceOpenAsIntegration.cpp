#include <Application/DocumentWorkspace.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace fs=std::filesystem;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
}
int main(int argc,char** argv) try {
    check(argc==2,"test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    check(directory.isValid(),"cannot create workspace resources");
    const auto first=directory.path()/"first.iisc", alias=directory.path()/"alias.png";
    { Artwork fixture(directory.path()); check(fixture.create(7,5)&&fixture.save(first),"cannot create native source"); }
    fs::create_hard_link(first,alias);
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest request;request.operation=WorkspaceOperation::open;request.id="first";request.path=first;
    auto result=execute_document_workspace(workspace,request);
    check(result.error.empty(),"cannot open first document");
    auto* owner=active_workspace_artwork(workspace);
    check(owner&&owner->add_layer("Preserved edit"),"cannot edit first document");
    const auto edited=owner->snapshot();
    request.operation=WorkspaceOperation::open_as;request.id="wrong";request.path=alias;request.format="png";
    result=execute_document_workspace(workspace,request);
    check(!result.error.empty()&&workspace.documents.size()==1&&active_workspace_artwork(workspace)==owner&&
          owner->snapshot()==edited&&owner->can_undo(),"a wrong decoder activated an alias or lost edits");
    request.id="alias";request.format="iisc";
    result=execute_document_workspace(workspace,request);
    check(result.error.empty()&&result.session.active=="first"&&workspace.documents.size()==1&&owner->snapshot()==edited,
          "a correctly decoded hard-link alias duplicated its document");
    auto pixels=makeRasterLayer(3,2,0xffabc123U);
    iiSharedCanvas::BitmapExportOptions options;options.format="png";
    const auto png=iiSharedCanvas::encodeBitmap(pixels,options);check(png.ok(),"cannot encode PNG");
    const auto misleading=directory.path()/"photo.jpg";
    iiFileProvider::native::File::create(misleading,{reinterpret_cast<const char*>(png.bytes.data()),png.bytes.size()});
    request.id="second";request.path=misleading;request.format="png";
    result=execute_document_workspace(workspace,request);
    check(result.error.empty()&&result.session.active=="second"&&workspace.documents.size()==2&&
          active_workspace_artwork(workspace)->document().extent.width==3&&owner->snapshot()==edited,
          "explicit decoding failed or replaced an already-open document");
    request.id="bad";request.format="jpeg";
    result=execute_document_workspace(workspace,request);
    check(!result.error.empty()&&result.session.active=="second"&&workspace.documents.size()==2,
          "a mismatched format changed the active document");
    std::cout<<"WORKSPACE_OPEN_AS_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

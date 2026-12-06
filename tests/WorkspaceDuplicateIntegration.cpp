#include <Application/DocumentWorkspace.h>
#include <Application/DuplicateRenderBudget.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc;doc.extent={2,1};doc.timeline.frameCount=2;
    auto a=makeRasterLayer(2,1,0);a.pixels[0]=0x80ff0000U;
    auto b=makeRasterLayer(2,1,0);b.pixels[0]=0x4000ff00U;
    auto top=makeRasterLayer(2,1,0);top.pixels[1]=0x800000ffU;
    doc.assets.emplace_back(RasterAsset{"a",std::move(a)});
    doc.assets.emplace_back(RasterAsset{"b",std::move(b)});
    doc.assets.emplace_back(RasterAsset{"top",std::move(top)});
    doc.assets.emplace_back(RasterAsset{"hidden",makeRasterLayer(2,1,0xffff00ffU)});
    DynamicBitmapContent animation;animation.frameIndices={0,1};
    doc.layers.emplace_back(DynamicBitmapLayer{{"base","Base"},std::move(animation)});
    doc.layers.emplace_back(StaticBitmapLayer{{"top-layer","Top"},StaticSource{"top"}});
    LayerProperties hidden{"hidden-layer","Hidden"};hidden.visible=false;
    doc.layers.emplace_back(StaticBitmapLayer{hidden,StaticSource{"hidden"}});
    doc.frames={{0,{{"base","a"}}},{1,{{"base","b"}}}};
    return doc;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"test resources required");
    DuplicateRenderLimits limits;limits.max_retained_bytes=1024*1024;limits.max_pixels=1024*1024;
    check(duplicate_render_fits(8,8,3,limits) && !duplicate_render_fits(0,1,1,limits) &&
          !duplicate_render_fits(1,1,30000,limits) &&
          !duplicate_render_fits(std::numeric_limits<std::uint64_t>::max(),2,2,limits),
          "duplicate budget ignored frame overhead or overflow");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(),"cannot create duplicate resources");
    DocumentWorkspaceState workspace(directory.path());
    WorkspaceRequest request;request.operation=WorkspaceOperation::create;request.id="source";request.width=2;request.height=1;
    auto state=execute_document_workspace(workspace,request);
    auto* original=active_workspace_artwork(workspace);
    check(state.error.empty() && original && original->replace(fixture()) && original->add_layer("Source edit") &&
          original->set_selection(SelectionGeometry::Rectangle,{0,0},{1,1}),"cannot prepare source");
    request={};request.operation=WorkspaceOperation::synchronize;
    state=execute_document_workspace(workspace,request);
    const auto revision=state.session.documents.front().revision;
    const auto source_bytes=original->snapshot();
    const auto source_selection=original->selection_mask_handle();
    const auto frame0=renderFrame(original->document(),0),frame1=renderFrame(original->document(),1);
    const auto recent=state.session.recent;
    request={};request.operation=WorkspaceOperation::duplicate;request.id="copy";request.source_id="source";
    request.display_name="작업 복사본";request.expected_revision=revision;
    state=execute_document_workspace(workspace,request);
    auto* copy=active_workspace_artwork(workspace);
    check(state.error.empty() && state.session.active=="copy" && state.session.documents.size()==2 &&
          state.session.documents.back().dirty && state.session.documents.back().path.empty() &&
          state.session.recent==recent && copy && copy!=original && copy->source().empty() &&
          workspace.documents.back().display_name==request.display_name &&
          !copy->can_undo() && copy->document().layers.size()==original->document().layers.size() &&
          renderFrame(copy->document(),0).pixels.pixels==frame0.pixels.pixels && original->snapshot()==source_bytes &&
          original->selection_mask_handle()==source_selection,
          "duplicate did not create an independent named unsaved document");
    check(copy->add_layer("Copy edit") && original->snapshot()==source_bytes && original->can_undo(),
          "editing the copy changed its source or undo history");
    request.id="merged";request.display_name="Merged";request.merge_visible=true;
    state=execute_document_workspace(workspace,request);
    auto* merged=active_workspace_artwork(workspace);
    check(state.error.empty() && merged && merged->document().layers.size()==1 &&
          renderFrame(merged->document(),0).pixels.pixels==frame0.pixels.pixels &&
          renderFrame(merged->document(),1).pixels.pixels==frame1.pixels.pixels &&
          original->snapshot()==source_bytes && original->selection_mask_handle()==source_selection && state.session.recent==recent,
          "merged duplicate changed transparency, animation, source or recent files");
    const auto count=workspace.documents.size();
    request.id="stale";request.expected_revision=revision+1;
    state=execute_document_workspace(workspace,request);
    check((!state.error.empty() || state.session.status==ii::document::Status::changed) &&
          workspace.documents.size()==count && active_workspace_artwork(workspace)==merged,
          "a stale duplicate request changed the workspace");
    WorkspaceRequest close;close.operation=WorkspaceOperation::close;close.id="merged";
    const auto pending=execute_document_workspace(workspace,close);
    check(pending.session.effect.kind==ii::document::EffectKind::decide_close,"dirty close did not wait");
    request.id="during-close";request.expected_revision=revision;
    state=execute_document_workspace(workspace,request);
    check(!state.error.empty() && workspace.documents.size()==count && active_workspace_artwork(workspace)==merged,
          "duplicate interrupted a pending close decision");
    WorkspaceRequest cancel;cancel.operation=WorkspaceOperation::decide;cancel.token=pending.session.effect.token;
    cancel.decision=ii::document::Decision::cancel;
    check(execute_document_workspace(workspace,cancel).session.status==ii::document::Status::cancelled,
          "cannot cancel close after rejected duplicate");
    request.id="invalid-name";request.display_name="first\nsecond";
    state=execute_document_workspace(workspace,request);
    check(!state.error.empty() && workspace.documents.size()==count && original->snapshot()==source_bytes,
          "a control character in a duplicate name changed the workspace");
    request.display_name="Merged";
    Document large;large.extent={8192,8192};large.timeline.frameCount=2;
    large.assets.emplace_back(RasterAsset{"tiny",makeRasterLayer(1,1,0xffffffffU)});
    large.layers.emplace_back(StaticBitmapLayer{{"tiny-layer","Tiny"},StaticSource{"tiny"}});
    check(original->replace(std::move(large)),"cannot prepare bounded-render fixture");
    WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
    const auto synced=execute_document_workspace(workspace,sync);
    const auto current=std::ranges::find(synced.session.documents,std::string{"source"},&ii::document::Document::id);
    check(current!=synced.session.documents.end(),"source metadata missing");
    const auto large_bytes=original->snapshot();
    request.id="too-large";request.expected_revision=current->revision;
    state=execute_document_workspace(workspace,request);
    check(!state.error.empty() && workspace.documents.size()==count && original->snapshot()==large_bytes,
          "render budget failure changed the source or created a duplicate");
    DuplicateRenderLimits narrow; narrow.max_retained_bytes=64; narrow.max_pixels=1024;
    DocumentWorkspaceState constrained(directory.path(),narrow);
    WorkspaceRequest small;small.operation=WorkspaceOperation::create;small.id="small";small.width=8;small.height=8;
    const auto created=execute_document_workspace(constrained,small);
    auto* small_source=active_workspace_artwork(constrained);
    check(created.error.empty() && small_source,"cannot prepare injected-budget source");
    const auto small_before=small_source->snapshot();
    WorkspaceRequest limited;limited.operation=WorkspaceOperation::duplicate;limited.id="limited";limited.source_id="small";
    limited.expected_revision=created.session.documents.front().revision;limited.display_name="Limited";limited.merge_visible=true;
    const auto refused=execute_document_workspace(constrained,limited);
    check(!refused.error.empty() && constrained.documents.size()==1 && small_source->snapshot()==small_before,
          "the owner supplied budget was ignored or changed the source");
    std::cout<<"WORKSPACE_DUPLICATE_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}

#include <Application/DocumentWorkspace.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

// Two detached, opaque photos on a uniform background; no file is involved.
Document scan() {
    Document document; document.extent={40,24};
    auto pixels=makeRasterLayer(40,24,0xffffffffU);
    for (int y=3;y<9;++y) for (int x=2;x<10;++x) pixels.pixels[std::size_t(y)*40+x]=0xffff0000U;
    for (int y=11;y<18;++y) for (int x=20;x<31;++x) pixels.pixels[std::size_t(y)*40+x]=0xff0000ffU;
    document.assets.emplace_back(RasterAsset{"scan",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"scan-layer","Scan"},StaticSource{"scan"}});
    return document;
}

ScannedPhotoLimits limits() {
    return {.background_tolerance=.08,.minimum_rectangularity=.7,.minimum_component_pixels=8,
            .maximum_pixels=16384,.maximum_photos=8,.maximum_boundary_points=16384,
            .maximum_geometry_comparisons=2000000,.maximum_output_pixels=16384,
            .maximum_render_bytes=1024*1024};
}
}

int main(int argc,char** argv) try {
    require(argc==2,"resource directory required");
    iiFileProvider::native::TemporaryDirectory temporary(std::filesystem::path{argv[1]});
    require(temporary.isValid(),"cannot create isolated test resources");
    DocumentWorkspaceState workspace(temporary.path());
    WorkspaceRequest create; create.operation=WorkspaceOperation::create; create.id="source";create.width=40;create.height=24;
    auto initial=execute_document_workspace(workspace,create);
    auto* source=active_workspace_artwork(workspace);
    require(initial.error.empty() && source && source->replace(scan()),"cannot prepare scan document");
    WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
    auto current=execute_document_workspace(workspace,sync);
    require(current.error.empty() && current.session.documents.size()==1,"cannot synchronize scan");
    const auto original=source->snapshot();const auto revision=current.session.documents.front().revision;
    const auto recent=current.session.recent;
    WorkspaceRequest split;split.operation=WorkspaceOperation::split_scanned_photos;
    split.source_id="source";split.id="photo-batch";split.display_name="Scan";
    split.expected_revision=revision;split.frame=0;split.scanned_photo_limits=limits();
    auto result=execute_document_workspace(workspace,split);
    require(result.error.empty() && result.session.status==ii::document::Status::ok &&
            result.session.documents.size()==3 && workspace.documents.size()==3 &&
            result.session.active=="photo-batch-2" && result.session.recent==recent,
            "multiple photographs were not published together as untitled documents");
    require(source->snapshot()==original && !source->has_selection() &&
            workspace.documents[1].display_name=="Scan 1" && workspace.documents[2].display_name=="Scan 2" &&
            workspace.documents[1].identity.empty() && workspace.documents[2].identity.empty(),
            "publishing photographs modified the source or created file identities");
    const auto first=renderFrame(workspace.documents[1].artwork->document(),0);
    const auto second=renderFrame(workspace.documents[2].artwork->document(),0);
    require(first.ok() && second.ok() && first.pixels.width==8 && first.pixels.height==6 &&
            second.pixels.width==11 && second.pixels.height==7 &&
            first.pixels.pixels.front()==0xffff0000U && second.pixels.pixels.front()==0xff0000ffU,
            "published documents lost their independent cropped pixels");
    const auto count=workspace.documents.size();const auto active=result.session.active;
    auto collision=execute_document_workspace(workspace,split);
    require(!collision.error.empty() && workspace.documents.size()==count &&
            collision.session.active==active && source->snapshot()==original,
            "a generated identity collision published partial documents");
    split.id="stale";split.expected_revision=revision+1;
    auto stale=execute_document_workspace(workspace,split);
    require((!stale.error.empty() || stale.session.status==ii::document::Status::changed) &&
            workspace.documents.size()==count && stale.session.active==active,
            "a stale source revision published a document");
    split.id="budget";split.expected_revision=revision;split.scanned_photo_limits.maximum_output_pixels=10;
    auto limited=execute_document_workspace(workspace,split);
    require(!limited.error.empty() && workspace.documents.size()==count && source->snapshot()==original,
            "an output budget failure published a partial batch");
    require(source->set_selection(SelectionGeometry::Rectangle,{18,9},{34,20},MaskOperation::Replace,{false,0}),
            "cannot prepare a rectangular single-photo selection");
    const auto selection=source->selection_mask_handle();
    split.id="selected";split.scanned_photo_limits=limits();
    auto selected=execute_document_workspace(workspace,split);
    require(selected.error.empty() && selected.session.documents.size()==count+1 &&
            selected.session.active=="selected-1" && source->selection_mask_handle()==selection &&
            source->snapshot()==original,
            "single-photo selection was not isolated or changed the source selection");
    const auto one=renderFrame(workspace.documents.back().artwork->document(),0);
    require(one.ok() && one.pixels.width==11 && one.pixels.height==7 &&
            one.pixels.pixels.front()==0xff0000ffU,"single-photo output is incorrect");
    require(source->set_selection(SelectionGeometry::Ellipse,{18,9},{34,20},MaskOperation::Replace,{false,0}),
            "cannot prepare a nonrectangular selection");
    const auto before_invalid=workspace.documents.size();split.id="ellipse";
    auto unsupported=execute_document_workspace(workspace,split);
    require(!unsupported.error.empty() && workspace.documents.size()==before_invalid && source->snapshot()==original,
            "a nonrectangular selection was silently replaced with its bounding box");
    WorkspaceRequest close;close.operation=WorkspaceOperation::close;close.id="selected-1";
    const auto pending=execute_document_workspace(workspace,close);
    require(pending.session.effect.kind==ii::document::EffectKind::decide_close,"dirty close did not request a decision");
    split.id="during-close";
    const auto busy=execute_document_workspace(workspace,split);
    require(!busy.error.empty() && busy.session.effect.token==pending.session.effect.token &&
            workspace.documents.size()==before_invalid,"scan interrupted a pending document decision");
    WorkspaceRequest cancel;cancel.operation=WorkspaceOperation::decide;cancel.token=pending.session.effect.token;
    cancel.decision=ii::document::Decision::cancel;
    require(execute_document_workspace(workspace,cancel).session.status==ii::document::Status::cancelled,
            "cannot cancel the pending document decision");
    require(source->clear_selection() && source->set_pixel_aspect_ratio({2,1}),"cannot prepare non-square pixels");
    current=execute_document_workspace(workspace,sync);
    const auto source_meta=std::ranges::find(current.session.documents,std::string{"source"},&ii::document::Document::id);
    require(source_meta!=current.session.documents.end(),"source metadata disappeared");
    const auto non_square=source->snapshot();split.id="non-square";split.expected_revision=source_meta->revision;
    const auto aspect=execute_document_workspace(workspace,split);
    require(!aspect.error.empty() && workspace.documents.size()==before_invalid && source->snapshot()==non_square,
            "unsupported pixel aspect changed the source or published a photo");
    std::cout << "WORKSPACE_SCANNED_PHOTOS_OK\n";return 0;
} catch(const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
